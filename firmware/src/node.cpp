#include "node.h"

#include "bytes.h"
#include "crypto.h"
#include "node_config.h"

#include <Arduino.h>
#include <esp_random.h>
#include <string.h>

namespace {

void fillAad(const AirPacket& pkt, uint8_t aad[5]) {
    // Magic, src, to, seq, flags. The hop byte is not authenticated.
    aad[0] = kAirMagic;
    aad[1] = pkt.src;
    aad[2] = pkt.to;
    aad[3] = pkt.seq;
    aad[4] = packFlags(pkt.audience, pkt.display);
}

int clampSnr(int snr) {
    if (snr > 127) return 127;
    if (snr < -128) return -128;
    return snr;
}

int channelFromWord(uint32_t word) {
    // Companion radios send kHz (MHz * 1000). Values >= 3_000_000 are Hz.
    const int64_t hz = word >= 3000000u ? static_cast<int64_t>(word) : static_cast<int64_t>(word) * 1000;
    int64_t num = hz - 850125000LL;
    num += num >= 0 ? 500000 : -500000;
    return static_cast<int>(num / 1000000);
}

bool cfgEqual(const RadioCfg& a, const RadioCfg& b) {
    return a.power == b.power && a.air_idx == b.air_idx && a.channel == b.channel && a.hops == b.hops;
}

}  // namespace

void Node::begin(Store& store, Radio& radio) {
    store_ = &store;
    radio_ = &radio;
}

void Node::setRecvFn(void (*fn)(const InboxItem&)) { recv_fn_ = fn; }

void Node::setDisplayFn(void (*fn)(const char*, size_t)) { display_fn_ = fn; }

void Node::setTime(uint32_t epoch) {
    epoch_ = epoch;
    epoch_ms_ = millis();
    time_set_ = true;
}

uint32_t Node::now() const {
    if (!time_set_) return millis() / 1000u;
    return epoch_ + (millis() - epoch_ms_) / 1000u;
}

int Node::snrFrom(int rssi) const {
    if (radio_->noiseKnown()) return rssi - radio_->noiseDbm();
    return rssi + 110;
}

int Node::freeOrigin() const {
    for (int i = 0; i < 4; ++i) {
        if (!origins_[i].used) return i;
    }
    return -1;
}

int Node::nextQueuedOrigin() const {
    int found = -1;
    uint16_t best = 0;
    for (int i = 0; i < 4; ++i) {
        if (!origins_[i].used || origins_[i].phase != PhQueued) continue;
        if (found < 0 || origins_[i].ticket < best) {
            found = i;
            best = origins_[i].ticket;
        }
    }
    return found;
}

int Node::relayCount() const {
    int n = 0;
    for (int i = 0; i < 4; ++i) {
        if (relays_[i].used) ++n;
    }
    return n;
}

bool Node::originOnAir() const {
    for (int i = 0; i < 4; ++i) {
        if (!origins_[i].used) continue;
        if (origins_[i].phase == PhCad || origins_[i].phase == PhTx || origins_[i].phase == PhAck) return true;
    }
    return false;
}

Act Node::enqueue(const AirPacket& pkt, bool want_ack, bool reconfig, const RadioCfg* next) {
    const int slot = freeOrigin();
    if (slot < 0) return Act::Rejected;
    OriginSlot& o = origins_[slot];
    const size_t n = airEncode(pkt, o.frame, sizeof o.frame);
    if (n == 0) return Act::BadArg;
    o.used = true;
    o.len = static_cast<uint8_t>(n);
    o.seq = pkt.seq;
    o.hop_start = pkt.hop_start;
    o.retries_left = 3;
    o.phase = PhQueued;
    o.want_ack = want_ack;
    o.acked = false;
    o.reconfig = reconfig;
    o.ticket = ticket_++;
    o.ack_deadline = 0;
    if (next != nullptr) o.next = *next;
    ++seq_;
    return Act::Ok;
}

Act Node::queueClear(Audience aud, uint8_t to, const uint8_t* text, size_t len, bool display, bool reconfig,
                     const RadioCfg* next) {
    if (len > kPayMax) return Act::BadArg;
    AirPacket pkt{};
    pkt.src = kNodeId;
    pkt.to = to;
    pkt.seq = seq_;
    pkt.hops = store_->radio().hops;
    pkt.hop_start = pkt.hops;
    pkt.audience = aud;
    pkt.display = display;
    pkt.payload_len = static_cast<uint8_t>(len);
    if (len && text != nullptr) memcpy(pkt.payload, text, len);
    return enqueue(pkt, aud == Audience::AudBroadcast, reconfig, next);
}

Act Node::queueSealed(Audience aud, uint8_t group, const uint8_t* plain, size_t len, bool display,
                      const uint8_t* key, bool reconfig, const RadioCfg* next) {
    if (len > kPayMax || key == nullptr) return Act::BadArg;
    AirPacket pkt{};
    pkt.src = kNodeId;
    pkt.to = 0;
    pkt.seq = seq_;
    const uint8_t hop_limit = next != nullptr ? next->hops : store_->radio().hops;
    pkt.hops = hop_limit;
    pkt.hop_start = hop_limit;
    pkt.audience = aud;
    pkt.display = aud == Audience::AudMgmt ? false : display;
    pkt.group = group;
    pkt.payload_len = static_cast<uint8_t>(len);
    esp_fill_random(pkt.nonce, kNonceLen);
    uint8_t aad[5];
    fillAad(pkt, aad);
    if (!gcmEncrypt(key, pkt.nonce, aad, 5, plain, len, pkt.payload, pkt.tag)) return Act::Rejected;
    return enqueue(pkt, false, reconfig, next);
}

Act Node::sendText(uint8_t scope, uint8_t to, uint8_t group, const uint8_t* text, size_t len, bool display) {
    if (len > kPayMax) return Act::BadArg;
    if (display && scope == 3) {
        if (display_fn_ != nullptr) display_fn_(reinterpret_cast<const char*>(text), len);
        return Act::Ok;
    }
    Act act = Act::BadArg;
    if (scope == 0) {
        if (to != 0 || group != 0) return Act::BadArg;
        act = queueClear(Audience::AudBroadcast, 0, text, len, display, false, nullptr);
    } else if (scope == 1) {
        if (to < 1 || to > 64 || group != 0) return Act::BadArg;
        act = queueClear(Audience::AudDirect, to, text, len, display, false, nullptr);
    } else if (scope == 2) {
        if (group < 1 || group > kUserGroups) return Act::BadArg;
        uint8_t key[16];
        if (!store_->groupKey(group, key)) return Act::UnknownGroup;
        act = queueSealed(Audience::AudGroup, group, text, len, display, key, false, nullptr);
    } else {
        return Act::BadArg;
    }
    if (act == Act::Ok && display && display_fn_ != nullptr) {
        display_fn_(reinterpret_cast<const char*>(text), len);
    }
    return act;
}

Act Node::setMesh(uint8_t on) {
    if (on > 1) return Act::BadArg;
    store_->setMesh(on == 1);
    return Act::Ok;
}

Act Node::putGroup(uint8_t id, const uint8_t key[16], bool local_only, const char* name) {
    if (id < 1 || id > kUserGroups || key == nullptr) return Act::BadArg;
    if (!local_only) {
        uint8_t plain[18];
        plain[0] = 0x01;
        plain[1] = id;
        memcpy(plain + 2, key, 16);
        const Act act = queueSealed(Audience::AudMgmt, 0, plain, sizeof plain, false, kMgmtKey, false, nullptr);
        if (act != Act::Ok) return act;
    }
    store_->putGroup(id, key, name);
    return Act::Ok;
}

Act Node::delGroup(uint8_t id, bool local_only) {
    if (id < 1 || id > kUserGroups) return Act::Rejected;
    if (!local_only) {
        uint8_t plain[2] = {0x02, id};
        const Act act = queueSealed(Audience::AudMgmt, 0, plain, sizeof plain, false, kMgmtKey, false, nullptr);
        if (act != Act::Ok) return act;
    }
    store_->clearGroup(id);
    return Act::Ok;
}

Act Node::setRadio(uint8_t power, uint32_t air_bps, uint8_t channel, uint8_t hops) {
    if (!isPowerStep(power)) return Act::BadArg;
    const int idx = airIndexFromBps(air_bps);
    if (idx < 0) return Act::BadArg;
    if (channel < kChannelMin || channel > kChannelMax) return Act::BadArg;
    if (hops < 1 || hops > kHopMax) return Act::BadArg;
    RadioCfg next{power, static_cast<uint8_t>(idx), channel, hops};
    if (cfgEqual(next, store_->radio())) return Act::Ok;
    uint8_t plain[8];
    plain[0] = 0x03;
    plain[1] = power;
    wr32(plain + 2, air_bps);
    plain[6] = channel;
    plain[7] = hops;
    return queueSealed(Audience::AudMgmt, 0, plain, sizeof plain, false, kMgmtKey, true, &next);
}

Act Node::setRole(uint8_t role) {
    if (role > static_cast<uint8_t>(NodeRole::ClientMute)) return Act::BadArg;
    store_->setRole(static_cast<NodeRole>(role));
    return Act::Ok;
}

Act Node::setNodeName(const char* name) {
    if (name == nullptr) return Act::BadArg;
    store_->setNodeName(name);
    return Act::Ok;
}

Act Node::setPublicName(const char* name) {
    if (name == nullptr) return Act::BadArg;
    store_->setPublicName(name);
    return Act::Ok;
}

Act Node::setTxPowerDbm(int dbm) {
    if (dbm < 0 || dbm > 30) return Act::BadArg;
    const RadioCfg cur = store_->radio();
    return setRadio(nearestPower(dbm), airBpsFromIndex(cur.air_idx), cur.channel, cur.hops);
}

Act Node::setFreqWord(uint32_t word) {
    const int channel = channelFromWord(word);
    if (channel < kChannelMin || channel > kChannelMax) return Act::BadArg;
    const RadioCfg cur = store_->radio();
    return setRadio(cur.power, airBpsFromIndex(cur.air_idx), static_cast<uint8_t>(channel), cur.hops);
}

bool Node::popInbox(InboxItem& out) {
    if (inbox_count_ == 0) return false;
    out = inbox_[inbox_head_];
    inbox_head_ = static_cast<uint8_t>((inbox_head_ + 1) % 12);
    --inbox_count_;
    return true;
}

void Node::deliver(const InboxItem& item) {
    if (inbox_count_ == 12) {
        inbox_head_ = static_cast<uint8_t>((inbox_head_ + 1) % 12);
        --inbox_count_;
    }
    const uint8_t tail = static_cast<uint8_t>((inbox_head_ + inbox_count_) % 12);
    inbox_[tail] = item;
    ++inbox_count_;
    if (item.display && display_fn_ != nullptr) display_fn_(item.text, item.text_len);
    if (recv_fn_ != nullptr) recv_fn_(item);
}

void Node::applyMgmt(const uint8_t* plain, size_t len) {
    if (len < 1 || plain == nullptr) return;
    const uint8_t cmd = plain[0];
    if (cmd == 0x01 && len >= 18) {
        const uint8_t id = plain[1];
        if (id >= 1 && id <= kUserGroups) store_->putGroup(id, plain + 2, nullptr);
        return;
    }
    if (cmd == 0x02 && len >= 2) {
        const uint8_t id = plain[1];
        if (id >= 1 && id <= kUserGroups) store_->clearGroup(id);
        return;
    }
    if (cmd == 0x03 && len >= 8) {
        const uint8_t power = isPowerStep(plain[1]) ? plain[1] : nearestPower(plain[1]);
        const uint32_t bps = rd32(plain + 2);
        const int idx = airIndexFromBps(bps);
        const uint8_t channel = plain[6];
        const uint8_t hops = plain[7];
        if (idx < 0 || channel < kChannelMin || channel > kChannelMax || hops < 1 || hops > kHopMax) return;
        pending_ = RadioCfg{power, static_cast<uint8_t>(idx), channel, hops};
        if (!have_pending_) pending_since_ = millis();
        have_pending_ = true;
    }
}

void Node::finishOrigin(OriginSlot& slot) {
    if (slot.reconfig) {
        pending_ = slot.next;
        if (!have_pending_) pending_since_ = millis();
        have_pending_ = true;
    }
    slot.used = false;
}

void Node::applyPending() {
    if (!have_pending_ || radio_ == nullptr || store_ == nullptr || !radio_->idle()) return;
    const RadioCfg next = pending_;
    const RadioCfg cur = store_->radio();
    const bool module = next.power != cur.power || next.air_idx != cur.air_idx || next.channel != cur.channel;
    if (module && !radio_->startConfig(next)) return;
    have_pending_ = false;
    store_->setRadio(next);
}

void Node::noteAck(uint8_t seq) {
    for (int i = 0; i < 4; ++i) {
        OriginSlot& o = origins_[i];
        if (!o.used || o.seq != seq) continue;
        if (o.phase == PhTx || o.phase == PhAck) o.acked = true;
    }
}

void Node::markHeard(uint8_t src, uint8_t seq) {
    for (int i = 0; i < 4; ++i) {
        if (relays_[i].used && relays_[i].src == src && relays_[i].seq == seq) relays_[i].heard_other = true;
    }
}

void Node::scheduleRelay(const AirPacket& heard, int snr) {
    if (heard.hops == 0 || store_ == nullptr) return;
    const uint32_t slot_ms = slotTimeMs(airBpsFromIndex(store_->radio().air_idx));
    const RelayDecision decision =
        planRelay(store_->role(), snr, heard.hops, store_->meshOn(), slot_ms, esp_random());
    if (!decision.relay) return;

    AirPacket copy = heard;
    airSetHops(copy, static_cast<uint8_t>(heard.hops - 1));
    uint8_t frame[kAirMax];
    const size_t n = airEncode(copy, frame, sizeof frame);
    if (n == 0) return;

    int slot = -1;
    for (int i = 0; i < 4; ++i) {
        if (relays_[i].used && relays_[i].src == heard.src && relays_[i].seq == heard.seq) {
            slot = i;
            break;
        }
    }
    if (slot >= 0) {
        const bool on_air = relays_[slot].cad || (air_op_ == AirOp::RelayTx && air_slot_ == slot);
        if (on_air) {
            relays_[slot].heard_other = false;
            return;
        }
    } else {
        for (int i = 0; i < 4; ++i) {
            if (!relays_[i].used) {
                slot = i;
                break;
            }
        }
        if (slot < 0) return;
    }

    RelaySlot& r = relays_[slot];
    r.used = true;
    memcpy(r.frame, frame, n);
    r.len = static_cast<uint8_t>(n);
    r.src = heard.src;
    r.seq = heard.seq;
    r.heard_hops = heard.hops;
    r.defers = 0;
    r.cancel_on_heard = decision.cancel_on_heard;
    r.heard_other = false;
    r.cad = false;
    r.due = millis() + decision.delay_ms;
}

void Node::handleRx(const uint8_t* frame, size_t len, int rssi) {
    AirPacket pkt;
    if (!airDecode(frame, len, pkt)) return;
    if (pkt.src == kNodeId) {
        noteAck(pkt.seq);
        return;
    }

    uint8_t plain[kPayMax];
    const uint8_t* text = pkt.payload;
    size_t text_len = pkt.payload_len;
    bool held = false;

    if (pkt.audience == Audience::AudGroup || pkt.audience == Audience::AudMgmt) {
        uint8_t key[16];
        if (pkt.audience == Audience::AudMgmt) {
            memcpy(key, kMgmtKey, 16);
            held = true;
        } else if (store_->groupKey(pkt.group, key)) {
            held = true;
        }
        if (held) {
            uint8_t aad[5];
            fillAad(pkt, aad);
            if (!gcmDecrypt(key, pkt.nonce, aad, 5, pkt.payload, pkt.payload_len, pkt.tag, plain)) return;
            text = plain;
            text_len = pkt.payload_len;
        }
    }

    const int snr = snrFrom(rssi);
    if (seen_.observe(pkt.src, pkt.seq)) {
        if (airIsRetry(pkt)) {
            bool queued = false;
            for (int i = 0; i < 4; ++i) {
                if (!relays_[i].used || relays_[i].src != pkt.src || relays_[i].seq != pkt.seq) continue;
                queued = true;
                relays_[i].heard_other = false;
            }
            if (!queued) scheduleRelay(pkt, snr);
        } else {
            markHeard(pkt.src, pkt.seq);
        }
        return;
    }

    if (pkt.audience == Audience::AudMgmt) {
        if (held) applyMgmt(text, text_len);
    } else {
        const bool audience = pkt.audience == Audience::AudBroadcast ||
                              (pkt.audience == Audience::AudDirect && pkt.to == kNodeId) ||
                              (pkt.audience == Audience::AudGroup && held);
        if (audience) {
            InboxItem item{};
            item.scope = static_cast<uint8_t>(pkt.audience);
            item.to = pkt.to;
            item.group = pkt.audience == Audience::AudGroup ? pkt.group : 0;
            item.src = pkt.src;
            item.seq = pkt.seq;
            item.hop_byte = packHop(pkt.hops, pkt.hop_start);
            item.rssi = static_cast<int16_t>(rssi);
            item.snr = static_cast<int8_t>(clampSnr(snr));
            item.display = (pkt.display && pkt.audience != Audience::AudMgmt) ? 1 : 0;
            item.timestamp = now();
            if (text_len > 160) text_len = 160;
            item.text_len = static_cast<uint8_t>(text_len);
            if (text_len) memcpy(item.text, text, text_len);
            item.text[text_len] = 0;
            deliver(item);
        }
    }
    scheduleRelay(pkt, snr);
}

void Node::serviceRelay(int index) {
    RelaySlot& r = relays_[index];
    if (shouldDropRelay(store_->role(), r.heard_hops, store_->meshOn()) ||
        (r.cancel_on_heard && r.heard_other)) {
        r.used = false;
        return;
    }
    if (!radio_->startCad()) return;
    r.cad = true;
    air_op_ = AirOp::RelayCad;
    air_slot_ = static_cast<int8_t>(index);
}

void Node::serviceOrigin(int index) {
    if (!radio_->startCad()) return;
    origins_[index].phase = PhCad;
    air_op_ = AirOp::OriginCad;
    air_slot_ = static_cast<int8_t>(index);
}

void Node::onCad(bool channel_busy) {
    const AirOp op = air_op_;
    const int slot = air_slot_;
    air_op_ = AirOp::None;
    air_slot_ = -1;
    if (slot < 0) return;

    if (op == AirOp::RelayCad) {
        RelaySlot& r = relays_[slot];
        r.cad = false;
        if (!r.used) return;
        if (shouldDropRelay(store_->role(), r.heard_hops, store_->meshOn()) ||
            (r.cancel_on_heard && r.heard_other)) {
            r.used = false;
            return;
        }
        if (channel_busy && r.defers < kLbtMaxDefers) {
            ++r.defers;
            r.due = millis() + slotTimeMs(airBpsFromIndex(store_->radio().air_idx));
            return;
        }
        if (radio_->startTx(r.frame, r.len)) {
            air_op_ = AirOp::RelayTx;
            air_slot_ = static_cast<int8_t>(slot);
        } else {
            r.due = millis();
        }
        return;
    }

    if (op == AirOp::OriginCad) {
        OriginSlot& o = origins_[slot];
        if (!o.used) return;
        // One channel check, then transmit. No SNR wait and no extra defers.
        if (radio_->startTx(o.frame, o.len)) {
            o.phase = PhTx;
            air_op_ = AirOp::OriginTx;
            air_slot_ = static_cast<int8_t>(slot);
        } else {
            o.phase = PhQueued;
        }
    }
}

void Node::onTxDone() {
    const AirOp op = air_op_;
    const int slot = air_slot_;
    air_op_ = AirOp::None;
    air_slot_ = -1;
    if (slot < 0) return;
    if (op == AirOp::RelayTx) {
        relays_[slot].used = false;
        return;
    }
    if (op != AirOp::OriginTx) return;
    OriginSlot& o = origins_[slot];
    if (!o.used) return;
    if (o.want_ack && !o.acked) {
        o.phase = PhAck;
        o.ack_deadline = millis() + broadcastAckWaitMs(slotTimeMs(airBpsFromIndex(store_->radio().air_idx)));
        return;
    }
    finishOrigin(o);
}

void Node::poll() {
    if (radio_ == nullptr || store_ == nullptr) return;

    uint8_t frame[kAirMax];
    size_t len = 0;
    int rssi = 0;
    while (radio_->takeRx(frame, sizeof frame, len, rssi)) handleRx(frame, len, rssi);

    if (radio_->takeTxDone()) onTxDone();

    bool busy = false;
    if (radio_->takeCad(busy)) onCad(busy);

    const uint32_t now = millis();
    for (int i = 0; i < 4; ++i) {
        OriginSlot& o = origins_[i];
        if (!o.used || o.phase != PhAck) continue;
        if (o.acked || static_cast<int32_t>(now - o.ack_deadline) >= 0) {
            if (o.acked || o.retries_left == 0) {
                finishOrigin(o);
                continue;
            }
            --o.retries_left;
            if (!airSetHops(o.frame, o.len, o.hop_start)) {
                finishOrigin(o);
                continue;
            }
            o.phase = PhQueued;
            o.acked = false;
        }
    }

    if (!radio_->idle() || air_op_ != AirOp::None) {
        // Config waits until the radio is idle. Relays already on the air finish first.
    } else {
        int due = -1;
        for (int i = 0; i < 4; ++i) {
            if (!relays_[i].used || relays_[i].cad) continue;
            if (static_cast<int32_t>(now - relays_[i].due) >= 0) {
                due = i;
                break;
            }
        }
        if (due >= 0) {
            serviceRelay(due);
        } else {
            const int origin = nextQueuedOrigin();
            if (origin >= 0) {
                serviceOrigin(origin);
            } else if (have_pending_ && relayCount() == 0 && !originOnAir()) {
                // Management radio changes stay on the old channel until relays finish.
                applyPending();
            }
        }
    }
}
