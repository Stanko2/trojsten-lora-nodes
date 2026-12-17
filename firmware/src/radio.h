#pragma once

#include "store.h"

#include <stddef.h>
#include <stdint.h>

// E22-900T30D UART. Mode 0 is M0=M1=low at 115200.
// Configuration is M1 high, M0 low, at 9600, then back.
// A matched antenna must be on the module SMA before any transmission.
// That is a hardware requirement; firmware does not refuse to transmit.
class Radio {
public:
    void begin(const RadioCfg& cfg);
    void poll();

    bool idle() const;
    bool busyBurst() const { return bursting_; }

    bool startTx(const uint8_t* frame, size_t len);
    bool takeTxDone();

    // Ambient RSSI. False while the read is still in flight.
    bool startCad();
    bool takeCad(bool& channel_busy);

    bool startConfig(const RadioCfg& cfg);
    bool configBusy() const;

    bool takeRx(uint8_t* frame, size_t cap, size_t& len, int& rssi_dbm);

    bool noiseKnown() const { return noise_known_; }
    int noiseDbm() const { return noise_dbm_; }
    // True after a configuration write is echoed back with the registers we sent.
    bool moduleOk() const { return module_ok_; }
    bool auxIsHigh() const;

private:
    enum class Phase : uint8_t {
        Idle,
        TxWaitAux,
        TxWaitDone,
        CadWaitAux,
        CadWaitResp,
        CfgWaitAux,
        CfgSettle,
        CfgWriteWait,
        CfgExitWait,
    };

    struct RxItem {
        uint8_t len;
        int rssi;
        uint8_t data[200];
    };

    void readUart();
    void closeBurst();
    void advance();
    void pushAir(const uint8_t* burst, size_t len);
    void noteConfigReply(const uint8_t* data, size_t len);
    void enterMode0();
    bool auxHigh() const;

    Phase phase_ = Phase::Idle;
    uint32_t t0_ = 0;
    bool saw_aux_low_ = false;
    bool tx_done_ = false;

    bool cad_ready_ = false;
    bool cad_busy_ = false;
    bool noise_known_ = false;
    int noise_dbm_ = 0;
    bool module_ok_ = false;
    uint8_t reg0_ = 0;
    uint8_t reg1_ = 0;
    uint8_t cfg_buf_[40]{};
    uint8_t cfg_len_ = 0;

    RadioCfg cfg_{};
    bool discard_rx_ = false;

    uint8_t tx_[200]{};
    uint8_t tx_len_ = 0;

    uint8_t burst_[210]{};
    size_t burst_len_ = 0;
    uint32_t burst_last_ = 0;
    bool bursting_ = false;

    RxItem rx_[4]{};
    uint8_t rx_head_ = 0;
    uint8_t rx_count_ = 0;
};
