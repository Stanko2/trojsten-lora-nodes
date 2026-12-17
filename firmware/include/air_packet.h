#pragma once

// On-air flood frame. No Arduino types. Layout is protocol.md.
//
// magic 0xA5, src, to, seq, hops, flags, body, CRC16-IBM little-endian.
// The E22 RSSI byte is not part of this frame. Strip it before airDecode.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static constexpr uint8_t kAirMagic = 0xA5;
static constexpr uint8_t kHopMax = 7;
static constexpr size_t kAirMax = 200;
static constexpr size_t kPayMax = 160;
static constexpr size_t kNonceLen = 12;
static constexpr size_t kTagLen = 16;

enum class Audience : uint8_t {
    AudBroadcast = 0,
    AudDirect = 1,
    AudGroup = 2,
    AudMgmt = 3,
};

// payload[] is cleartext for broadcast/direct and ciphertext for group/management.
struct AirPacket {
    uint8_t src;
    uint8_t to;
    uint8_t seq;
    uint8_t hops;
    uint8_t hop_start;
    Audience audience;
    bool display;
    uint8_t group;
    uint8_t payload[kPayMax];
    uint8_t payload_len;
    uint8_t nonce[kNonceLen];
    uint8_t tag[kTagLen];
};

// CRC-16 with poly 0xA001 and init 0xFFFF (reflected, xorout 0).
// Check value: crc16Ibm("123456789", 9) == 0x4B37.
inline uint16_t crc16Ibm(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    if (data == nullptr) return crc;
    for (size_t i = 0; i < len; ++i) {
        crc = static_cast<uint16_t>(crc ^ data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 1u)
                crc = static_cast<uint16_t>((crc >> 1) ^ 0xA001u);
            else
                crc = static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

// Bits 0–2 remaining, bits 3–5 hop_start. Bits 6–7 stay 0.
inline uint8_t packHop(uint8_t hops, uint8_t hop_start) {
    return static_cast<uint8_t>((hops & 7u) | ((hop_start & 7u) << 3));
}

inline uint8_t packFlags(Audience audience, bool display) {
    return static_cast<uint8_t>((static_cast<uint8_t>(audience) & 0x03u) |
                                (display ? 0x04u : 0u));
}

// A retry is a copy whose remaining hops were restored to hop_start.
inline bool airIsRetry(uint8_t hops, uint8_t hop_start) {
    return hop_start > 0 && hops == hop_start;
}

inline bool airIsRetry(const AirPacket& pkt) {
    return airIsRetry(pkt.hops, pkt.hop_start);
}

// dBm = raw - 256. The module uses raw 0 for a saturated 0 dBm reading.
inline int rssiDbm(uint8_t raw) {
    if (raw == 0) return 0;
    return static_cast<int>(raw) - 256;
}

inline void airSetHops(AirPacket& pkt, uint8_t hops_remaining) {
    pkt.hops = hops_remaining > kHopMax ? kHopMax : hops_remaining;
}

// Patch the hop byte of an encoded frame and rewrite the CRC.
// hop_start is left as it was. Returns false if the buffer is not a frame.
inline bool airSetHops(uint8_t* frame, size_t len, uint8_t hops_remaining) {
    if (frame == nullptr || len < 8 || len > kAirMax) return false;
    if (frame[0] != kAirMagic) return false;
    if (hops_remaining > kHopMax) return false;
    const uint16_t got = static_cast<uint16_t>(frame[len - 2] | (frame[len - 1] << 8));
    if (crc16Ibm(frame, len - 2) != got) return false;
    const uint8_t hop_start = static_cast<uint8_t>((frame[4] >> 3) & 7u);
    frame[4] = packHop(hops_remaining, hop_start);
    const uint16_t crc = crc16Ibm(frame, len - 2);
    frame[len - 2] = static_cast<uint8_t>(crc & 0xFFu);
    frame[len - 1] = static_cast<uint8_t>(crc >> 8);
    return true;
}

// Writes the frame, including CRC, and returns its length. Returns 0 on bad input.
inline size_t airEncode(const AirPacket& pkt, uint8_t* out, size_t cap) {
    const uint8_t aud = static_cast<uint8_t>(pkt.audience);
    if (out == nullptr || aud > 3) return 0;
    if (pkt.src < 1 || pkt.src > 64) return 0;
    if (pkt.hops > kHopMax || pkt.hop_start > kHopMax) return 0;
    if (pkt.payload_len > kPayMax) return 0;

    size_t body = 0;
    if (aud == static_cast<uint8_t>(Audience::AudBroadcast)) {
        if (pkt.to != 0) return 0;
        body = static_cast<size_t>(1 + pkt.payload_len);
    } else if (aud == static_cast<uint8_t>(Audience::AudDirect)) {
        if (pkt.to < 1 || pkt.to > 64) return 0;
        body = static_cast<size_t>(1 + pkt.payload_len);
    } else if (aud == static_cast<uint8_t>(Audience::AudGroup)) {
        if (pkt.group < 1 || pkt.group > 7) return 0;
        body = static_cast<size_t>(1 + kNonceLen + 1 + pkt.payload_len + kTagLen);
    } else {
        body = static_cast<size_t>(kNonceLen + 1 + pkt.payload_len + kTagLen);
    }

    const size_t total = 6 + body + 2;
    if (total > kAirMax || total > cap) return 0;

    uint8_t tmp[kAirMax];
    tmp[0] = kAirMagic;
    tmp[1] = pkt.src;
    tmp[2] = pkt.to;
    tmp[3] = pkt.seq;
    tmp[4] = packHop(pkt.hops, pkt.hop_start);
    tmp[5] = packFlags(pkt.audience, pkt.display);

    size_t n = 6;
    if (aud == static_cast<uint8_t>(Audience::AudGroup)) {
        tmp[n++] = pkt.group;
        memcpy(tmp + n, pkt.nonce, kNonceLen);
        n += kNonceLen;
    } else if (aud == static_cast<uint8_t>(Audience::AudMgmt)) {
        memcpy(tmp + n, pkt.nonce, kNonceLen);
        n += kNonceLen;
    }
    tmp[n++] = pkt.payload_len;
    if (pkt.payload_len) memcpy(tmp + n, pkt.payload, pkt.payload_len);
    n += pkt.payload_len;
    if (aud == static_cast<uint8_t>(Audience::AudGroup) ||
        aud == static_cast<uint8_t>(Audience::AudMgmt)) {
        memcpy(tmp + n, pkt.tag, kTagLen);
        n += kTagLen;
    }

    const uint16_t crc = crc16Ibm(tmp, n);
    tmp[n++] = static_cast<uint8_t>(crc & 0xFFu);
    tmp[n++] = static_cast<uint8_t>(crc >> 8);
    if (n != total) return 0;
    memcpy(out, tmp, total);
    return total;
}

// Checks magic, length, and CRC, then the body length for the audience.
inline bool airDecode(const uint8_t* in, size_t len, AirPacket& pkt) {
    if (in == nullptr || len < 8 || len > kAirMax) return false;
    if (in[0] != kAirMagic) return false;
    const uint16_t got = static_cast<uint16_t>(in[len - 2] | (in[len - 1] << 8));
    if (crc16Ibm(in, len - 2) != got) return false;

    const uint8_t src = in[1];
    if (src < 1 || src > 64) return false;
    const uint8_t aud = static_cast<uint8_t>(in[5] & 0x03u);
    const size_t body_len = len - 8;
    const uint8_t* body = in + 6;

    AirPacket out{};
    out.src = src;
    out.to = in[2];
    out.seq = in[3];
    out.hops = static_cast<uint8_t>(in[4] & 7u);
    out.hop_start = static_cast<uint8_t>((in[4] >> 3) & 7u);
    out.audience = static_cast<Audience>(aud);
    out.display = (in[5] & 0x04u) != 0;

    if (aud == static_cast<uint8_t>(Audience::AudBroadcast) ||
        aud == static_cast<uint8_t>(Audience::AudDirect)) {
        if (body_len < 1) return false;
        const uint8_t pay = body[0];
        if (pay > kPayMax) return false;
        if (static_cast<size_t>(pay) + 1u != body_len) return false;
        if (aud == static_cast<uint8_t>(Audience::AudBroadcast)) {
            if (out.to != 0) return false;
        } else if (out.to < 1 || out.to > 64) {
            return false;
        }
        out.payload_len = pay;
        if (pay) memcpy(out.payload, body + 1, pay);
    } else if (aud == static_cast<uint8_t>(Audience::AudGroup)) {
        if (body_len < 1 + kNonceLen + 1 + kTagLen) return false;
        out.group = body[0];
        if (out.group < 1 || out.group > 7) return false;
        memcpy(out.nonce, body + 1, kNonceLen);
        const uint8_t pay = body[1 + kNonceLen];
        if (pay > kPayMax) return false;
        if (static_cast<size_t>(pay) + 1u + kNonceLen + 1u + kTagLen != body_len) return false;
        out.payload_len = pay;
        if (pay) memcpy(out.payload, body + 1 + kNonceLen + 1, pay);
        memcpy(out.tag, body + 1 + kNonceLen + 1 + pay, kTagLen);
    } else {
        if (body_len < kNonceLen + 1 + kTagLen) return false;
        memcpy(out.nonce, body, kNonceLen);
        const uint8_t pay = body[kNonceLen];
        if (pay > kPayMax) return false;
        if (static_cast<size_t>(pay) + kNonceLen + 1u + kTagLen != body_len) return false;
        out.payload_len = pay;
        if (pay) memcpy(out.payload, body + kNonceLen + 1, pay);
        memcpy(out.tag, body + kNonceLen + 1 + pay, kTagLen);
    }

    pkt = out;
    return true;
}

// 32-bit window of recent seq values for each src in 1..64.
// observe() returns true when seq is already in that window (a duplicate).
// A retry is still a duplicate here; the relay path checks airIsRetry itself.
class SeenTable {
public:
    bool observe(uint8_t src, uint8_t seq) {
        if (src < 1 || src > 64) return false;
        if (!have_[src]) {
            have_[src] = true;
            newest_[src] = seq;
            window_[src] = 1u;
            return false;
        }
        const uint8_t newest = newest_[src];
        const uint8_t forward = static_cast<uint8_t>(seq - newest);
        if (forward == 0) return true;
        if (forward < 128) {
            if (forward >= 32) {
                window_[src] = 1u;
            } else {
                window_[src] = (window_[src] << forward) | 1u;
            }
            newest_[src] = seq;
            return false;
        }
        const uint8_t back = static_cast<uint8_t>(newest - seq);
        if (back >= 32) return false;
        const uint32_t bit = 1u << back;
        if (window_[src] & bit) return true;
        window_[src] |= bit;
        return false;
    }

private:
    bool have_[65]{};
    uint8_t newest_[65]{};
    uint32_t window_[65]{};
};
