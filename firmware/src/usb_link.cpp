#include "usb_link.h"

#include "bytes.h"
#include "node_config.h"
#include "ui.h"

#include <Arduino.h>
#include <string.h>

namespace {

constexpr uint8_t kMagic = 0xC3;
constexpr uint8_t kSend = 0x01;
constexpr uint8_t kDisplay = 0x02;
constexpr uint8_t kMesh = 0x03;
constexpr uint8_t kStatus = 0x04;
constexpr uint8_t kGroupPut = 0x05;
constexpr uint8_t kGroupDel = 0x06;
constexpr uint8_t kGroupList = 0x07;
constexpr uint8_t kSetRadio = 0x08;
constexpr uint8_t kSetRole = 0x09;
constexpr uint8_t kRecv = 0x0A;
constexpr uint8_t kErr = 0x0B;
constexpr uint16_t kMaxPayload = 192;

}  // namespace

void UsbLink::begin() { Serial.begin(kUsbBaud); }

bool UsbLink::hostUp() const {
    if (!host_seen_) return false;
    return static_cast<uint32_t>(millis() - host_ms_) < 4000u;
}

void UsbLink::sendFrame(uint8_t type, const uint8_t* payload, uint16_t len) {
    if (len > kMaxPayload) len = kMaxPayload;
    uint8_t raw[4 + kMaxPayload + 2];
    raw[0] = kMagic;
    raw[1] = type;
    wr16(raw + 2, len);
    if (len && payload != nullptr) memcpy(raw + 4, payload, len);
    const uint16_t crc = crc16Ibm(raw, static_cast<size_t>(4 + len));
    wr16(raw + 4 + len, crc);
    Serial.write(raw, static_cast<size_t>(6 + len));
}

void UsbLink::sendErr(uint8_t code, uint8_t cmd) {
    const uint8_t payload[2] = {code, cmd};
    sendFrame(kErr, payload, 2);
}

void UsbLink::pushRecv(const InboxItem& item) {
    uint8_t payload[10 + 160];
    payload[0] = item.scope;
    payload[1] = item.to;
    payload[2] = item.group;
    payload[3] = item.src;
    payload[4] = item.seq;
    payload[5] = item.hop_byte;
    wr16(payload + 6, static_cast<uint16_t>(item.rssi));
    payload[8] = static_cast<uint8_t>(item.snr);
    payload[9] = item.display;
    const uint8_t n = item.text_len > 160 ? 160 : item.text_len;
    if (n) memcpy(payload + 10, item.text, n);
    sendFrame(kRecv, payload, static_cast<uint16_t>(10 + n));
}

void UsbLink::handle(Node& node, Ui& ui, bool ble_up, uint8_t type, const uint8_t* payload, uint16_t len) {
    Act act = Act::Ok;
    switch (type) {
    case kSend:
    case kDisplay:
        if (len < 3) {
            sendErr(2, type);
            return;
        }
        act = node.sendText(payload[0], payload[1], payload[2], payload + 3, static_cast<size_t>(len - 3),
                            type == kDisplay);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    case kMesh:
        if (len < 1) {
            sendErr(2, type);
            return;
        }
        act = node.setMesh(payload[0]);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    case kStatus: {
        const RadioCfg cfg = node.store().radio();
        uint8_t body[16]{};
        body[0] = kNodeId;
        body[1] = node.store().meshOn() ? 1 : 0;
        body[2] = static_cast<uint8_t>(node.store().role());
        wr16(body + 3, ui.batteryMv());
        body[5] = cfg.channel;
        wr32(body + 6, airBpsFromIndex(cfg.air_idx));
        body[10] = cfg.power;
        body[11] = cfg.hops;
        body[12] = hostUp() ? 1 : 0;
        body[13] = ble_up ? 1 : 0;
        body[14] = node.radioAuxHigh() ? 1 : 0;
        body[15] = node.radioReady() ? 1 : 0;
        sendFrame(kStatus, body, 16);
        return;
    }
    case kGroupPut:
        if (len < 18) {
            sendErr(2, type);
            return;
        }
        act = node.putGroup(payload[0], payload + 2, payload[1] != 0);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    case kGroupDel:
        if (len < 2) {
            sendErr(2, type);
            return;
        }
        act = node.delGroup(payload[0], payload[1] != 0);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    case kGroupList: {
        uint8_t body[1 + 7 * 17]{};
        uint8_t count = 0;
        size_t o = 1;
        for (uint8_t id = 1; id <= kUserGroups; ++id) {
            uint8_t key[16];
            if (!node.store().groupKey(id, key)) continue;
            body[o++] = id;
            memcpy(body + o, key, 16);
            o += 16;
            ++count;
        }
        body[0] = count;
        sendFrame(kGroupList, body, static_cast<uint16_t>(o));
        return;
    }
    case kSetRadio: {
        if (len < 7) {
            sendErr(2, type);
            return;
        }
        act = node.setRadio(payload[0], rd32(payload + 1), payload[5], payload[6]);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    }
    case kSetRole:
        if (len < 1) {
            sendErr(2, type);
            return;
        }
        act = node.setRole(payload[0]);
        if (act != Act::Ok) sendErr(static_cast<uint8_t>(act), type);
        return;
    default:
        sendErr(1, type);
        return;
    }
}

void UsbLink::poll(Node& node, Ui& ui, bool ble_up) {
    while (Serial.available() > 0) {
        const int v = Serial.read();
        if (v < 0) break;
        const uint8_t b = static_cast<uint8_t>(v);
        if (state_ == 0) {
            if (b != kMagic) continue;
            buf_[0] = b;
            state_ = 1;
            continue;
        }
        if (state_ == 1) {
            type_ = b;
            buf_[1] = b;
            state_ = 2;
            continue;
        }
        if (state_ == 2) {
            buf_[2] = b;
            state_ = 3;
            continue;
        }
        if (state_ == 3) {
            buf_[3] = b;
            need_ = rd16(buf_ + 2);
            got_ = 0;
            if (need_ > kMaxPayload) {
                state_ = 0;
                continue;
            }
            state_ = need_ == 0 ? 5 : 4;
            continue;
        }
        if (state_ == 4) {
            buf_[4 + got_] = b;
            ++got_;
            if (got_ >= need_) state_ = 5;
            continue;
        }
        if (state_ == 5) {
            buf_[4 + need_] = b;
            state_ = 6;
            continue;
        }
        const uint16_t got_crc = static_cast<uint16_t>(buf_[4 + need_] | (static_cast<uint16_t>(b) << 8));
        const uint16_t expect = crc16Ibm(buf_, static_cast<size_t>(4 + need_));
        state_ = 0;
        if (got_crc != expect) {
            sendErr(1, type_);
            continue;
        }
        host_seen_ = true;
        host_ms_ = millis();
        handle(node, ui, ble_up, type_, buf_ + 4, need_);
    }
}
