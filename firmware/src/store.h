#pragma once

#include "flood_logic.h"
#include "node_config.h"

#include <stddef.h>
#include <stdint.h>

// Air-rate table, index 0..7. E22 REG0 low bits. Default index 4 is 9600.
inline uint32_t airBpsFromIndex(uint8_t index) {
    static const uint32_t kBps[8] = {300, 1200, 2400, 4800, 9600, 19200, 38400, 62500};
    if (index > 7) index = 4;
    return kBps[index];
}

inline int airIndexFromBps(uint32_t bps) {
    for (uint8_t i = 0; i < 8; ++i) {
        if (airBpsFromIndex(i) == bps) return i;
    }
    return -1;
}

inline bool isPowerStep(uint8_t dbm) {
    for (uint8_t s : kPowerSteps) {
        if (s == dbm) return true;
    }
    return false;
}

inline uint8_t nearestPower(int dbm) {
    uint8_t best = kPowerSteps[0];
    int best_d = 1000;
    for (uint8_t s : kPowerSteps) {
        int d = dbm - static_cast<int>(s);
        if (d < 0) d = -d;
        if (d < best_d) {
            best_d = d;
            best = s;
        }
    }
    return best;
}

struct RadioCfg {
    uint8_t power;
    uint8_t air_idx;
    uint8_t channel;
    uint8_t hops;
};

// NVS namespace "lora". Radio, role, mesh, names, and groups 1..7 survive reboot.
class Store {
public:
    void begin();

    RadioCfg radio() const;
    void setRadio(const RadioCfg& cfg);

    NodeRole role() const { return role_; }
    void setRole(NodeRole role);

    bool meshOn() const { return mesh_; }
    void setMesh(bool on);

    const char* nodeName() const { return node_name_; }
    const char* publicName() const { return public_name_; }
    void setNodeName(const char* name);
    void setPublicName(const char* name);

    bool groupUsed(uint8_t id) const;
    bool groupKey(uint8_t id, uint8_t key[16]) const;
    void groupName(uint8_t id, char out[32]) const;
    // name null keeps the stored name. A new slot with a null name is blank.
    void putGroup(uint8_t id, const uint8_t key[16], const char* name);
    void clearGroup(uint8_t id);

    uint8_t usedGroupCount() const;

private:
    struct Slot {
        uint8_t used;
        uint8_t key[16];
        char name[32];
    };

    void save() const;
    void defaults();
    static void copyName(char* dst, size_t cap, const char* src);

    uint8_t power_ = kDefaultPowerDbm;
    uint8_t air_idx_ = 4;
    uint8_t channel_ = kDefaultChannel;
    uint8_t hops_ = kDefaultHopLimit;
    NodeRole role_ = NodeRole::Client;
    bool mesh_ = true;
    char node_name_[32]{};
    char public_name_[32]{};
    Slot groups_[kUserGroups]{};
};
