#pragma once

#include "air_packet.h"
#include "radio.h"
#include "store.h"

#include <stddef.h>
#include <stdint.h>

// USB ERR codes. BLE maps these at the companion edge.
enum class Act : uint8_t { Ok = 0, BadArg = 2, UnknownGroup = 3, Rejected = 4 };

struct InboxItem {
    uint8_t scope;
    uint8_t to;
    uint8_t group;
    uint8_t src;
    uint8_t seq;
    uint8_t hop_byte;
    int16_t rssi;
    int8_t snr;
    uint8_t display;
    uint8_t text_len;
    uint32_t timestamp;
    char text[161];
};

class Node {
public:
    void begin(Store& store, Radio& radio);
    void poll();

    void setRecvFn(void (*fn)(const InboxItem&));
    void setDisplayFn(void (*fn)(const char*, size_t));

    Act sendText(uint8_t scope, uint8_t to, uint8_t group, const uint8_t* text, size_t len, bool display);
    Act setMesh(uint8_t on);
    Act putGroup(uint8_t id, const uint8_t key[16], bool local_only, const char* name = nullptr);
    Act delGroup(uint8_t id, bool local_only);
    Act setRadio(uint8_t power, uint32_t air_bps, uint8_t channel, uint8_t hops);
    Act setRole(uint8_t role);
    Act setNodeName(const char* name);
    Act setPublicName(const char* name);
    // 0..30 inclusive, snapped to 21/24/27/30. Outside that is BadArg.
    Act setTxPowerDbm(int dbm);
    // Companion kHz (MHz*1000) or true Hz (>= 3_000_000).
    Act setFreqWord(uint32_t word);

    void setTime(uint32_t epoch);
    uint32_t now() const;

    bool popInbox(InboxItem& out);
    bool inboxEmpty() const { return inbox_count_ == 0; }

    Store& store() { return *store_; }
    bool radioAuxHigh() const { return radio_ != nullptr && radio_->auxIsHigh(); }
    bool radioReady() const { return radio_ != nullptr && radio_->moduleOk(); }

private:
    enum : uint8_t { PhQueued = 0, PhCad = 1, PhTx = 2, PhAck = 3 };

    struct RelaySlot {
        bool used;
        uint8_t frame[kAirMax];
        uint8_t len;
        uint8_t src;
        uint8_t seq;
        uint8_t heard_hops;
        uint8_t defers;
        bool cancel_on_heard;
        bool heard_other;
        bool cad;
        uint32_t due;
    };

    struct OriginSlot {
        bool used;
        uint8_t frame[kAirMax];
        uint8_t len;
        uint8_t seq;
        uint8_t hop_start;
        uint8_t retries_left;
        uint8_t phase;
        bool want_ack;
        bool acked;
        bool reconfig;
        uint16_t ticket;
        uint32_t ack_deadline;
        RadioCfg next;
    };

    enum class AirOp : uint8_t { None, RelayCad, RelayTx, OriginCad, OriginTx };

    Act enqueue(const AirPacket& pkt, bool want_ack, bool reconfig, const RadioCfg* next);
    Act queueClear(Audience aud, uint8_t to, const uint8_t* text, size_t len, bool display, bool reconfig,
                   const RadioCfg* next);
    Act queueSealed(Audience aud, uint8_t group, const uint8_t* plain, size_t len, bool display,
                    const uint8_t* key, bool reconfig, const RadioCfg* next);

    void handleRx(const uint8_t* frame, size_t len, int rssi);
    void scheduleRelay(const AirPacket& heard, int snr);
    void markHeard(uint8_t src, uint8_t seq);
    void noteAck(uint8_t seq);
    void deliver(const InboxItem& item);
    void applyMgmt(const uint8_t* plain, size_t len);
    void finishOrigin(OriginSlot& slot);
    void applyPending();
    int snrFrom(int rssi) const;
    int freeOrigin() const;
    int nextQueuedOrigin() const;
    int relayCount() const;
    bool originOnAir() const;
    void serviceRelay(int index);
    void serviceOrigin(int index);
    void onCad(bool channel_busy);
    void onTxDone();

    Store* store_ = nullptr;
    Radio* radio_ = nullptr;
    void (*recv_fn_)(const InboxItem&) = nullptr;
    void (*display_fn_)(const char*, size_t) = nullptr;

    SeenTable seen_{};
    uint8_t seq_ = 1;
    uint16_t ticket_ = 1;

    RelaySlot relays_[4]{};
    OriginSlot origins_[4]{};
    AirOp air_op_ = AirOp::None;
    int8_t air_slot_ = -1;

    bool have_pending_ = false;
    uint32_t pending_since_ = 0;
    RadioCfg pending_{};

    InboxItem inbox_[12]{};
    uint8_t inbox_head_ = 0;
    uint8_t inbox_count_ = 0;

    uint32_t epoch_ = 0;
    uint32_t epoch_ms_ = 0;
    bool time_set_ = false;
};
