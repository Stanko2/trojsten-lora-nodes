#include "radio.h"

#include "air_packet.h"
#include "flood_logic.h"
#include "pins.h"

#include <Arduino.h>
#include <string.h>

// Ambient-noise read: register 0x00, one byte. The module answers C1 00 01 and the RSSI byte.
// C1 00 02 with the noise in the last byte is accepted as well.
// The address and length are required. A bare C0 C1 C2 C3 stays open, and the next UART
// bytes — the packet — are taken as that command instead of going on the air.
static const uint8_t kCadCmd[] = {0xC0, 0xC1, 0xC2, 0xC3, 0x00, 0x01};

static uint8_t powerBits(uint8_t dbm) {
    switch (dbm) {
    case 30:
        return 0;
    case 27:
        return 1;
    case 24:
        return 2;
    default:
        return 3;  // 21 dBm
    }
}

bool Radio::auxHigh() const {
    return digitalRead(kPinAux) == HIGH;
}

bool Radio::auxIsHigh() const { return auxHigh(); }

void Radio::enterMode0() {
    digitalWrite(kPinM0, LOW);
    digitalWrite(kPinM1, LOW);
}

void Radio::begin(const RadioCfg& cfg) {
    cfg_ = cfg;
    pinMode(kPinM0, OUTPUT);
    pinMode(kPinM1, OUTPUT);
    pinMode(kPinAux, INPUT);
    enterMode0();
    Serial2.setRxBufferSize(512);
    Serial2.setTxBufferSize(512);
    Serial2.begin(115200, SERIAL_8N1, kPinE22Rx, kPinE22Tx);
    startConfig(cfg_);
    const uint32_t t0 = millis();
    while (configBusy() && static_cast<uint32_t>(millis() - t0) < 2000u) {
        poll();
        yield();
    }
    if (configBusy()) {
        discard_rx_ = false;
        enterMode0();
        Serial2.updateBaudRate(115200);
        phase_ = Phase::Idle;
    }
}

bool Radio::idle() const {
    return phase_ == Phase::Idle;
}

bool Radio::configBusy() const {
    return phase_ == Phase::CfgWaitAux || phase_ == Phase::CfgSettle || phase_ == Phase::CfgWriteWait ||
           phase_ == Phase::CfgExitWait;
}

bool Radio::startTx(const uint8_t* frame, size_t len) {
    // Antenna: do not transmit unless a matched load is on the E22 SMA.
    if (!idle() || frame == nullptr || len == 0 || len > kAirMax) return false;
    memcpy(tx_, frame, len);
    tx_len_ = static_cast<uint8_t>(len);
    saw_aux_low_ = false;
    tx_done_ = false;
    t0_ = millis();
    phase_ = Phase::TxWaitAux;
    return true;
}

bool Radio::takeTxDone() {
    if (!tx_done_) return false;
    tx_done_ = false;
    return true;
}

bool Radio::startCad() {
    // AUX may still be low from the previous op. CadWaitAux waits for it.
    if (!idle() || bursting_) return false;
    t0_ = millis();
    cad_ready_ = false;
    phase_ = Phase::CadWaitAux;
    return true;
}

bool Radio::takeCad(bool& channel_busy) {
    if (!cad_ready_) return false;
    cad_ready_ = false;
    channel_busy = cad_busy_;
    return true;
}

bool Radio::startConfig(const RadioCfg& cfg) {
    if (!idle()) return false;
    cfg_ = cfg;
    module_ok_ = false;
    cfg_len_ = 0;
    discard_rx_ = true;
    t0_ = millis();
    phase_ = Phase::CfgWaitAux;
    return true;
}

bool Radio::takeRx(uint8_t* frame, size_t cap, size_t& len, int& rssi_dbm) {
    if (rx_count_ == 0) return false;
    const RxItem& item = rx_[rx_head_];
    if (item.len > cap) {
        rx_head_ = static_cast<uint8_t>((rx_head_ + 1) % 4);
        --rx_count_;
        return false;
    }
    memcpy(frame, item.data, item.len);
    len = item.len;
    rssi_dbm = item.rssi;
    rx_head_ = static_cast<uint8_t>((rx_head_ + 1) % 4);
    --rx_count_;
    return true;
}

void Radio::pushAir(const uint8_t* burst, size_t len) {
    if (len < 2) return;
    const size_t frame_len = len - 1;
    if (frame_len < 8 || frame_len > kAirMax) return;
    if (rx_count_ == 4) {
        rx_head_ = static_cast<uint8_t>((rx_head_ + 1) % 4);
        --rx_count_;
    }
    const uint8_t slot = static_cast<uint8_t>((rx_head_ + rx_count_) % 4);
    RxItem& item = rx_[slot];
    item.len = static_cast<uint8_t>(frame_len);
    item.rssi = rssiDbm(burst[len - 1]);
    memcpy(item.data, burst, frame_len);
    ++rx_count_;
}

void Radio::closeBurst() {
    const size_t len = burst_len_;
    uint8_t copy[210];
    if (len > 0 && len <= sizeof copy) memcpy(copy, burst_, len);
    burst_len_ = 0;
    bursting_ = false;
    if (len == 0) return;

    if (phase_ == Phase::CfgWriteWait) noteConfigReply(copy, len);
    if (discard_rx_) return;

    if (phase_ == Phase::CadWaitResp) {
        const bool shape = len >= 4 && copy[0] == 0xC1 && copy[1] == 0x00 &&
                           (copy[2] == 0x01 || copy[2] == 0x02);
        if (shape) {
            const uint8_t raw = copy[2] == 0x01 ? copy[3] : copy[len - 1];
            noise_dbm_ = rssiDbm(raw);
            noise_known_ = true;
            cad_busy_ = lbtBusy(noise_dbm_);
            cad_ready_ = true;
            phase_ = Phase::Idle;
            return;
        }
        cad_busy_ = false;
        cad_ready_ = true;
        phase_ = Phase::Idle;
        pushAir(copy, len);
        return;
    }

    pushAir(copy, len);
}

void Radio::readUart() {
    while (Serial2.available() > 0) {
        const int v = Serial2.read();
        if (v < 0) break;
        if (burst_len_ < sizeof burst_) burst_[burst_len_++] = static_cast<uint8_t>(v);
        burst_last_ = millis();
        bursting_ = true;
        if (burst_len_ == sizeof burst_) closeBurst();
    }
    if (bursting_ && burst_len_ > 0 && static_cast<uint32_t>(millis() - burst_last_) >= 15u) {
        closeBurst();
    }
}

void Radio::advance() {
    const uint32_t now = millis();
    switch (phase_) {
    case Phase::Idle:
        break;
    case Phase::TxWaitAux:
        if (auxHigh() && Serial2.availableForWrite() >= tx_len_) {
            // Hardware requirement: matched antenna on the E22 SMA. No software lock.
            Serial2.write(tx_, tx_len_);
            saw_aux_low_ = false;
            t0_ = now;
            phase_ = Phase::TxWaitDone;
        } else if (static_cast<uint32_t>(now - t0_) > 500u) {
            tx_done_ = true;
            phase_ = Phase::Idle;
        }
        break;
    case Phase::TxWaitDone:
        if (!auxHigh()) saw_aux_low_ = true;
        if (auxHigh() && (saw_aux_low_ || static_cast<uint32_t>(now - t0_) > 25u)) {
            tx_done_ = true;
            phase_ = Phase::Idle;
        } else if (static_cast<uint32_t>(now - t0_) > 3000u) {
            tx_done_ = true;
            phase_ = Phase::Idle;
        }
        break;
    case Phase::CadWaitAux:
        if (!bursting_ && auxHigh() && Serial2.availableForWrite() >= static_cast<int>(sizeof kCadCmd)) {
            Serial2.write(kCadCmd, sizeof kCadCmd);
            t0_ = now;
            phase_ = Phase::CadWaitResp;
        } else if (static_cast<uint32_t>(now - t0_) > 200u) {
            cad_busy_ = true;
            cad_ready_ = true;
            phase_ = Phase::Idle;
        }
        break;
    case Phase::CadWaitResp:
        if (static_cast<uint32_t>(now - t0_) > 400u ||
            (static_cast<uint32_t>(now - t0_) > 150u && !bursting_)) {
            if (bursting_) closeBurst();
            if (phase_ == Phase::CadWaitResp) {
                cad_busy_ = false;
                cad_ready_ = true;
                phase_ = Phase::Idle;
            }
        }
        break;
    case Phase::CfgWaitAux:
        if (auxHigh() || static_cast<uint32_t>(now - t0_) > 400u) {
            digitalWrite(kPinM0, LOW);
            digitalWrite(kPinM1, HIGH);
            t0_ = now;
            phase_ = Phase::CfgSettle;
        }
        break;
    case Phase::CfgSettle:
        if ((auxHigh() && static_cast<uint32_t>(now - t0_) > 10u) || static_cast<uint32_t>(now - t0_) > 300u) {
            Serial2.updateBaudRate(9600);
            reg0_ = static_cast<uint8_t>(0xE0 | (cfg_.air_idx & 7u));
            reg1_ = static_cast<uint8_t>(0x20 | powerBits(cfg_.power));
            // ADDH, ADDL, NETID, REG0, REG1, channel, REG3, crypt. Crypt reads back as 0.
            uint8_t cmd[12] = {0xC0, 0x00, 0x09, 0x00, 0x00, 0x00, reg0_, reg1_, cfg_.channel, 0x90, 0x00, 0x00};
            cfg_len_ = 0;
            Serial2.write(cmd, sizeof cmd);
            t0_ = now;
            phase_ = Phase::CfgWriteWait;
        }
        break;
    case Phase::CfgWriteWait:
        // AUX is already high when the write starts, so do not leave on that.
        // Stay until the C1 echo arrives, or 500 ms, then return to mode 0.
        if (module_ok_ || static_cast<uint32_t>(now - t0_) > 500u) {
            enterMode0();
            t0_ = now;
            phase_ = Phase::CfgExitWait;
        }
        break;
    case Phase::CfgExitWait:
        if ((auxHigh() && static_cast<uint32_t>(now - t0_) > 10u) || static_cast<uint32_t>(now - t0_) > 400u) {
            Serial2.updateBaudRate(115200);
            discard_rx_ = false;
            burst_len_ = 0;
            bursting_ = false;
            phase_ = Phase::Idle;
        }
        break;
    }
}

void Radio::noteConfigReply(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len && cfg_len_ < sizeof cfg_buf_; ++i) cfg_buf_[cfg_len_++] = data[i];
    for (size_t i = 0; i + 10 <= cfg_len_; ++i) {
        if (cfg_buf_[i] != 0xC1 || cfg_buf_[i + 1] != 0x00 || cfg_buf_[i + 2] != 0x09) continue;
        const uint8_t* b = cfg_buf_ + i + 3;
        if (b[3] == reg0_ && b[4] == reg1_ && b[5] == cfg_.channel && b[6] == 0x90) module_ok_ = true;
    }
}

void Radio::poll() {
    readUart();
    advance();
}
