#include "ble_link.h"

#include "bytes.h"
#include "node.h"
#include "node_config.h"
#include "ui.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp32-hal-alloc-ble-mem.h>
#include <esp_random.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr char kSvc[] = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr char kRx[] = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr char kTx[] = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

BleLink* g_ble = nullptr;
NimBLECharacteristic* g_tx = nullptr;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

class RxCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* c, NimBLEConnInfo&) override {
        if (g_ble == nullptr || c == nullptr) return;
        const NimBLEAttValue v = c->getValue();
        if (v.size() > 0) g_ble->pushCmd(v.data(), v.size());
    }
};

class ServerCb : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo&) override {
        if (g_ble) g_ble->setConnected(true);
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
        // The host task restarts advertising via advertiseOnDisconnect.
        // Starting it again here can stall that task, and then the radio goes quiet.
        if (g_ble) g_ble->setConnected(false);
    }
};

uint8_t mapAct(Act act) {
    if (act == Act::UnknownGroup) return 2;
    if (act == Act::Rejected) return 3;
    return 6;
}

const char* roleToken(NodeRole role) {
    switch (role) {
    case NodeRole::Router:
        return "router";
    case NodeRole::Repeater:
        return "repeater";
    case NodeRole::RouterLate:
        return "router_late";
    case NodeRole::ClientMute:
        return "client_mute";
    case NodeRole::Client:
    default:
        return "client";
    }
}

void lowerCopy(char* dst, size_t cap, const char* src) {
    size_t i = 0;
    for (; src[i] && i + 1 < cap; ++i) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        dst[i] = c;
    }
    dst[i] = 0;
}

void copyField(char* dst, size_t cap, const uint8_t* src, size_t n) {
    size_t i = 0;
    for (; i + 1 < cap && i < n && src[i] != 0; ++i) dst[i] = static_cast<char>(src[i]);
    dst[i] = 0;
}

bool prefixOk(const uint8_t* pre) {
    if (pre[0] < 1 || pre[0] > 64) return false;
    const bool zeros = pre[1] == 0 && pre[2] == 0 && pre[3] == 0 && pre[4] == 0 && pre[5] == 0;
    const bool mark = pre[1] == 'N' && pre[2] == 'O';
    return zeros || mark;
}

int clamp4(int snr) {
    const int v = snr * 4;
    if (v > 127) return 127;
    if (v < -128) return -128;
    return v;
}

}  // namespace

void BleLink::setConnected(bool on) {
    connected_ = on;
    if (!on) contacts_ = false;
}

void BleLink::pushCmd(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) return;
    if (len > 244) len = 244;
    portENTER_CRITICAL(&g_mux);
    if (q_count_ < 6) {
        Cmd& cmd = queue_[(q_head_ + q_count_) % 6];
        cmd.len = static_cast<uint16_t>(len);
        memcpy(cmd.data, data, len);
        ++q_count_;
    }
    portEXIT_CRITICAL(&g_mux);
}

void BleLink::notify(const uint8_t* data, size_t len) {
    if (!connected_ || g_tx == nullptr || data == nullptr || len == 0 || len > 240) return;
    g_tx->setValue(data, len);
    g_tx->notify();
}

void BleLink::notifyWaiting() {
    if (contacts_) return;
    const uint8_t b = 0x83;
    notify(&b, 1);
}

void BleLink::begin() {
    g_ble = this;
    char name[16];
    snprintf(name, sizeof name, "MeshCore-%02u", static_cast<unsigned>(kNodeId));
    NimBLEDevice::init(name);
    NimBLEDevice::setMTU(247);
    NimBLEDevice::setPower(9);
    NimBLEDevice::setSecurityAuth(false, false, false);

    NimBLEServer* server = NimBLEDevice::createServer();
    server->setCallbacks(new ServerCb());
    server->advertiseOnDisconnect(true);
    NimBLEService* svc = server->createService(kSvc);
    NimBLECharacteristic* rx =
        svc->createCharacteristic(kRx, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    g_tx = svc->createCharacteristic(kTx, NIMBLE_PROPERTY::NOTIFY);
    rx->setCallbacks(new RxCb());
    svc->start();

    // Flags + the 128-bit UART UUID + "MeshCore" is exactly one legacy advert.
    // The full MeshCore-NN name is in the scan response, which is what the phone lists.
    NimBLEAdvertisementData advData;
    advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    advData.addServiceUUID(NimBLEUUID(kSvc));
    // Incomplete, so a scanner keeps the complete MeshCore-NN from the scan response.
    advData.setName("MeshCore", false);
    NimBLEAdvertisementData scanData;
    scanData.setName(name);

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->setMinInterval(0x20);
    adv->setMaxInterval(0x40);
    adv->enableScanResponse(true);
    adv->setAdvertisementData(advData);
    adv->setScanResponseData(scanData);
    adv->start();
}

void BleLink::sendDeviceInfo() {
    uint8_t b[82];
    memset(b, 0, sizeof b);
    b[0] = 0x0D;
    b[1] = 10;
    b[2] = 32;
    b[3] = kMaxChannels;
    memcpy(b + 8, "16 Dec 2026", 11);
    memcpy(b + 20, "LOLIN32 Lite E22", 16);
    memcpy(b + 60, "1.0.0", 5);
    b[80] = 1;
    b[81] = 1;
    notify(b, 82);
}

void BleLink::sendSelf(Node& node) {
    uint8_t b[96];
    memset(b, 0, sizeof b);
    const RadioCfg cfg = node.store().radio();
    b[0] = 0x05;
    b[1] = 1;
    b[2] = cfg.power;
    b[3] = 30;
    b[4] = kNodeId;
    b[5] = 'N';
    b[6] = 'O';
    // Bytes 36-47 stay 0 (no advert location). Frequency is hertz.
    const uint32_t hz = 850125000u + static_cast<uint32_t>(cfg.channel) * 1000000u;
    wr32(b + 48, hz);
    wr32(b + 52, 250000u);
    b[56] = 9;
    b[57] = 5;
    const char* name = node.store().nodeName();
    size_t n = strlen(name);
    if (n > 31) n = 31;
    memcpy(b + 58, name, n);
    notify(b, 58 + n);
}

void BleLink::sendContacts(Node& node) {
    if (!connected_) {
        contacts_ = false;
        return;
    }
    if (contact_next_ > 64) {
        uint8_t end[5];
        end[0] = 0x04;
        wr32(end + 1, node.now());
        notify(end, 5);
        contacts_ = false;
        return;
    }
    const uint8_t id = contact_next_++;
    uint8_t c[148];
    memset(c, 0, sizeof c);
    c[0] = 0x03;
    c[1] = id;
    c[2] = 'N';
    c[3] = 'O';
    c[33] = 1;
    char name[32];
    if (id == kNodeId) {
        strncpy(name, node.store().nodeName(), 31);
        name[31] = 0;
    } else {
        snprintf(name, sizeof name, "Node-%02u", static_cast<unsigned>(id));
    }
    memcpy(c + 100, name, strlen(name));
    wr32(c + 132, node.now());
    wr32(c + 144, node.now());
    notify(c, 148);
}

void BleLink::handle(Node& node, Ui& ui, const uint8_t* d, size_t len) {
    if (len == 0) return;
    const uint8_t cmd = d[0];
    auto ok = [&]() {
        const uint8_t b = 0x00;
        notify(&b, 1);
    };
    auto err = [&](uint8_t code) {
        const uint8_t b[2] = {0x01, code};
        notify(b, 2);
    };

    switch (cmd) {
    case 0x01:
        sendSelf(node);
        return;
    case 0x16:
        sendDeviceInfo();
        return;
    case 0x05: {
        uint8_t b[5];
        b[0] = 0x09;
        wr32(b + 1, node.now());
        notify(b, 5);
        return;
    }
    case 0x06:
        if (len < 5) {
            err(6);
            return;
        }
        node.setTime(rd32(d + 1));
        ok();
        return;
    case 0x04: {
        uint8_t start[5];
        start[0] = 0x02;
        wr32(start + 1, 64);
        notify(start, 5);
        contact_next_ = 1;
        contacts_ = true;
        contact_ms_ = millis();
        return;
    }
    case 0x1F: {
        if (len < 2) {
            err(6);
            return;
        }
        const uint8_t idx = d[1];
        if (idx >= kMaxChannels) {
            err(2);
            return;
        }
        uint8_t b[50];
        memset(b, 0, sizeof b);
        b[0] = 0x12;
        b[1] = idx;
        if (idx == 0) {
            const char* name = node.store().publicName();
            memcpy(b + 2, name, strlen(name));
            memcpy(b + 34, kPublicSecret, 16);
        } else if (node.store().groupUsed(idx)) {
            char name[32];
            node.store().groupName(idx, name);
            memcpy(b + 2, name, strlen(name));
            node.store().groupKey(idx, b + 34);
        }
        notify(b, 50);
        return;
    }
    case 0x20: {
        if (len < 50) {
            err(6);
            return;
        }
        const uint8_t idx = d[1];
        if (idx >= kMaxChannels) {
            err(2);
            return;
        }
        char name[32];
        copyField(name, sizeof name, d + 2, 32);
        if (idx == 0) {
            node.setPublicName(name);
            ok();
            return;
        }
        bool zero = true;
        for (int i = 0; i < 16; ++i) {
            if (d[34 + i] != 0) zero = false;
        }
        if (zero) {
            const Act act = node.delGroup(idx, false);
            if (act != Act::Ok) err(mapAct(act));
            else ok();
            return;
        }
        const Act act = node.putGroup(idx, d + 34, false, name);
        if (act != Act::Ok) err(mapAct(act));
        else ok();
        return;
    }
    case 0x03: {
        if (len < 7) {
            err(6);
            return;
        }
        const uint8_t idx = d[2];
        if (idx >= kMaxChannels) {
            err(2);
            return;
        }
        char text[161];
        copyField(text, sizeof text, d + 7, len - 7);
        char body[161];
        snprintf(body, sizeof body, "%s: %s", node.store().nodeName(), text);
        const uint8_t scope = idx == 0 ? 0 : 2;
        const Act act = node.sendText(scope, 0, idx, reinterpret_cast<const uint8_t*>(body), strlen(body), false);
        if (act != Act::Ok) err(mapAct(act));
        else ok();
        return;
    }
    case 0x02: {
        if (len < 13) {
            err(6);
            return;
        }
        if (!prefixOk(d + 7)) {
            err(2);
            return;
        }
        const uint8_t dest = d[7];
        const size_t tlen = len - 13;
        const Act act = node.sendText(1, dest, 0, d + 13, tlen > 160 ? 160 : tlen, false);
        if (act != Act::Ok) {
            err(mapAct(act));
            return;
        }
        uint8_t b[10];
        b[0] = 0x06;
        b[1] = 0;
        const uint32_t tag = esp_random();
        const uint32_t timeout = 5000;
        wr32(b + 2, tag);
        wr32(b + 6, timeout);
        notify(b, 10);
        return;
    }
    case 0x0A: {
        InboxItem item;
        if (!node.popInbox(item)) {
            const uint8_t b = 0x0A;
            notify(&b, 1);
            return;
        }
        uint8_t b[200];
        size_t i = 0;
        const uint8_t n = item.text_len > 160 ? 160 : item.text_len;
        if (item.scope == 1) {
            b[i++] = 0x10;
            b[i++] = static_cast<uint8_t>(clamp4(item.snr));
            b[i++] = 0;
            b[i++] = 0;
            b[i++] = item.src;
            b[i++] = 'N';
            b[i++] = 'O';
            b[i++] = 0;
            b[i++] = 0;
            b[i++] = 0;
            b[i++] = 0xFF;
            b[i++] = 0;
            wr32(b + i, item.timestamp);
            i += 4;
        } else {
            b[i++] = 0x11;
            b[i++] = static_cast<uint8_t>(clamp4(item.snr));
            b[i++] = 0;
            b[i++] = 0;
            b[i++] = item.scope == 2 ? item.group : 0;
            b[i++] = static_cast<uint8_t>(item.hop_byte & 7u);
            b[i++] = 0;
            wr32(b + i, item.timestamp);
            i += 4;
        }
        if (n) memcpy(b + i, item.text, n);
        i += n;
        notify(b, i);
        return;
    }
    case 0x14: {
        uint8_t b[11];
        memset(b, 0, sizeof b);
        b[0] = 0x0C;
        wr16(b + 1, ui.batteryMv());
        notify(b, 11);
        return;
    }
    case 0x0C: {
        if (len < 2) {
            err(6);
            return;
        }
        const int power = d[1];
        const Act act = node.setTxPowerDbm(power);
        if (act != Act::Ok) err(mapAct(act));
        else ok();
        return;
    }
    case 0x0B: {
        if (len < 11) {
            err(6);
            return;
        }
        const Act act = node.setFreqWord(rd32(d + 1));
        if (act != Act::Ok) err(mapAct(act));
        else ok();
        return;
    }
    case 0x08: {
        if (len < 2) {
            err(6);
            return;
        }
        char name[32];
        copyField(name, sizeof name, d + 1, len - 1);
        node.setNodeName(name);
        ok();
        return;
    }
    case 0x28: {
        char text[96];
        const RadioCfg cfg = node.store().radio();
        snprintf(text, sizeof text, "role:%s,mesh:%u,hop_limit:%u,air:%lu", roleToken(node.store().role()),
                 node.store().meshOn() ? 1u : 0u, static_cast<unsigned>(cfg.hops),
                 static_cast<unsigned long>(airBpsFromIndex(cfg.air_idx)));
        uint8_t b[97];
        b[0] = 0x15;
        const size_t n = strlen(text);
        memcpy(b + 1, text, n);
        notify(b, 1 + n);
        return;
    }
    case 0x29: {
        if (len < 4) {
            err(6);
            return;
        }
        char raw[80];
        copyField(raw, sizeof raw, d + 1, len - 1);
        char* colon = strchr(raw, ':');
        if (colon == nullptr || colon == raw) {
            err(6);
            return;
        }
        *colon = 0;
        char* val = colon + 1;
        char key[32];
        lowerCopy(key, sizeof key, raw);
        lowerCopy(val, strlen(val) + 1, val);
        const RadioCfg cfg = node.store().radio();
        if (strcmp(key, "role") == 0) {
            uint8_t role = 0xFF;
            if (strcmp(val, "client") == 0) role = 0;
            else if (strcmp(val, "router") == 0) role = 1;
            else if (strcmp(val, "repeater") == 0 || strcmp(val, "rpt") == 0) role = 2;
            else if (strcmp(val, "router_late") == 0 || strcmp(val, "routerlate") == 0 || strcmp(val, "late") == 0)
                role = 3;
            else if (strcmp(val, "client_mute") == 0 || strcmp(val, "clientmute") == 0 || strcmp(val, "mute") == 0)
                role = 4;
            if (role == 0xFF) {
                err(6);
                return;
            }
            node.setRole(role);
            ok();
            return;
        }
        if (strcmp(key, "mesh") == 0) {
            uint8_t on = 0xFF;
            if (strcmp(val, "1") == 0 || strcmp(val, "on") == 0 || strcmp(val, "true") == 0) on = 1;
            else if (strcmp(val, "0") == 0 || strcmp(val, "off") == 0 || strcmp(val, "false") == 0) on = 0;
            if (on == 0xFF) {
                err(6);
                return;
            }
            node.setMesh(on);
            ok();
            return;
        }
        if (strcmp(key, "hop_limit") == 0 || strcmp(key, "hops") == 0) {
            const int hops = atoi(val);
            if (hops < 1 || hops > 7) {
                err(6);
                return;
            }
            const Act act = node.setRadio(cfg.power, airBpsFromIndex(cfg.air_idx), cfg.channel,
                                          static_cast<uint8_t>(hops));
            if (act != Act::Ok) err(mapAct(act));
            else ok();
            return;
        }
        if (strcmp(key, "air") == 0) {
            const uint32_t bps = static_cast<uint32_t>(strtoul(val, nullptr, 10));
            if (airIndexFromBps(bps) < 0) {
                err(6);
                return;
            }
            const Act act = node.setRadio(cfg.power, bps, cfg.channel, cfg.hops);
            if (act != Act::Ok) err(mapAct(act));
            else ok();
            return;
        }
        err(6);
        return;
    }
    case 0x13:
        reboot_ = true;
        reboot_at_ = millis() + 80;
        return;
    case 0x1C:
        ok();
        return;
    default:
        err(1);
        return;
    }
}

void BleLink::poll(Node& node, Ui& ui) {
    if (reboot_ && static_cast<int32_t>(millis() - reboot_at_) >= 0) ESP.restart();
    if (contacts_) {
        const uint32_t now = millis();
        if (static_cast<uint32_t>(now - contact_ms_) < 20u) return;
        sendContacts(node);
        contact_ms_ = now;
        return;
    }
    Cmd cmd{};
    bool have = false;
    portENTER_CRITICAL(&g_mux);
    if (q_count_ > 0) {
        cmd = queue_[q_head_];
        q_head_ = static_cast<uint8_t>((q_head_ + 1) % 6);
        --q_count_;
        have = true;
    }
    portEXIT_CRITICAL(&g_mux);
    if (have) handle(node, ui, cmd.data, cmd.len);
}
