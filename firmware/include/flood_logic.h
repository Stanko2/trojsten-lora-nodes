#pragma once

// Managed-flood timing. No Arduino types. protocol.md defines the same rules.
// random(0, N) is the half-open range [0, N): random_unit % N.

#include <stdint.h>

enum class NodeRole : uint8_t {
    Client = 0,
    Router = 1,
    Repeater = 2,
    RouterLate = 3,
    ClientMute = 4,
};

struct RelayDecision {
    bool relay;
    bool cancel_on_heard;
    uint32_t delay_ms;
};

static constexpr int kSnrMin = -20;
static constexpr int kSnrMax = 10;
static constexpr int kCwMin = 3;
static constexpr int kCwMax = 8;

// Defer one slot when ambient noise is above this, at most this many times.
static constexpr int kLbtThresholdDbm = -100;
static constexpr int kLbtMaxDefers = 4;

// Map SNR from kSnrMin..kSnrMax onto CW kCwMin..kCwMax.
// A weaker signal gets the smaller window. Integer division.
inline int contentionWindow(int snr_db) {
    if (snr_db < kSnrMin) snr_db = kSnrMin;
    if (snr_db > kSnrMax) snr_db = kSnrMax;
    return kCwMin + (snr_db - kSnrMin) * (kCwMax - kCwMin) / (kSnrMax - kSnrMin);
}

// Time to send 24 bytes (192 bits) at air_bps, rounded up, and at least 20 ms.
// At 9600 bps that is 20 ms. A zero rate reports the floor.
inline uint32_t slotTimeMs(uint32_t air_bps) {
    if (air_bps == 0) return 20;
    const uint32_t ms = (192000u + air_bps - 1u) / air_bps;
    return ms < 20u ? 20u : ms;
}

inline bool lbtBusy(int noise_dbm) {
    return noise_dbm > kLbtThresholdDbm;
}

// True when this node must not schedule a relay.
inline bool shouldDropRelay(NodeRole role, uint8_t hops, bool mesh_on) {
    if (!mesh_on) return true;
    if (hops == 0) return true;
    if (role == NodeRole::ClientMute) return true;
    return false;
}

// Longest role delay: RouterLate at CW kCwMax and the largest random draw.
// The originator waits this long for any copy of its own broadcast.
inline uint32_t broadcastAckWaitMs(uint32_t slot_ms) {
    const uint32_t cw = static_cast<uint32_t>(kCwMax);
    const uint32_t max_slots = (2u * cw) + ((1u << cw) - 1u) + (2u * cw);
    return max_slots * slot_ms;
}

inline uint32_t floodRandomSlots(uint32_t random_unit, uint32_t exclusive_max) {
    if (exclusive_max == 0) return 0;
    return random_unit % exclusive_max;
}

// Schedule a relay. hops is the remaining count on the heard packet.
// slot_ms comes from slotTimeMs. random_unit is one caller-supplied draw.
inline RelayDecision planRelay(NodeRole role, int snr_db, uint8_t hops, bool mesh_on,
                               uint32_t slot_ms, uint32_t random_unit) {
    RelayDecision d{false, false, 0};
    if (shouldDropRelay(role, hops, mesh_on)) return d;

    const uint32_t cw = static_cast<uint32_t>(contentionWindow(snr_db));
    const uint32_t cw_max = static_cast<uint32_t>(kCwMax);
    const uint32_t client_fixed = 2u * cw_max;
    const uint32_t client_spread = floodRandomSlots(random_unit, 1u << cw);

    switch (role) {
    case NodeRole::Router:
    case NodeRole::Repeater:
        d.relay = true;
        d.cancel_on_heard = false;
        d.delay_ms = floodRandomSlots(random_unit, 2u * cw) * slot_ms;
        break;
    case NodeRole::Client:
        d.relay = true;
        d.cancel_on_heard = true;
        d.delay_ms = (client_fixed + client_spread) * slot_ms;
        break;
    case NodeRole::RouterLate:
        d.relay = true;
        d.cancel_on_heard = true;
        d.delay_ms = (client_fixed + client_spread + client_fixed) * slot_ms;
        break;
    case NodeRole::ClientMute:
        break;
    }
    return d;
}
