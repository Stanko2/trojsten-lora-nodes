#include "store.h"

#include "air_packet.h"

#include <Preferences.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint32_t kMagic = 0x61726F4Cu;  // 'Lora'
constexpr uint8_t kVer = 1;
constexpr char kNs[] = "lora";

void forceTerm(char* s, size_t cap) {
    s[cap - 1] = 0;
    for (size_t i = 0; i < cap; ++i) {
        if (s[i] == 0) return;
    }
    s[cap - 1] = 0;
}

}  // namespace

void Store::copyName(char* dst, size_t cap, const char* src) {
    if (cap == 0) return;
    if (src == nullptr) {
        dst[0] = 0;
        return;
    }
    size_t i = 0;
    for (; i + 1 < cap && src[i]; ++i) dst[i] = src[i];
    dst[i] = 0;
}

void Store::defaults() {
    power_ = kDefaultPowerDbm;
    air_idx_ = 4;
    channel_ = kDefaultChannel;
    hops_ = kDefaultHopLimit;
    role_ = NodeRole::Client;
    mesh_ = true;
    snprintf(node_name_, sizeof node_name_, "Node-%02u", static_cast<unsigned>(kNodeId));
    copyName(public_name_, sizeof public_name_, "Public");
    memset(groups_, 0, sizeof groups_);
}

void Store::save() const {
    struct Blob {
        uint32_t magic;
        uint8_t ver;
        uint8_t power;
        uint8_t air_idx;
        uint8_t channel;
        uint8_t hops;
        uint8_t role;
        uint8_t mesh;
        char node_name[32];
        char public_name[32];
        Slot groups[kUserGroups];
    } blob{};
    blob.magic = kMagic;
    blob.ver = kVer;
    blob.power = power_;
    blob.air_idx = air_idx_;
    blob.channel = channel_;
    blob.hops = hops_;
    blob.role = static_cast<uint8_t>(role_);
    blob.mesh = mesh_ ? 1 : 0;
    memcpy(blob.node_name, node_name_, sizeof blob.node_name);
    memcpy(blob.public_name, public_name_, sizeof blob.public_name);
    memcpy(blob.groups, groups_, sizeof blob.groups);

    Preferences prefs;
    if (!prefs.begin(kNs, false)) return;
    prefs.putBytes("cfg", &blob, sizeof blob);
    prefs.end();
}

void Store::begin() {
    defaults();
    Preferences prefs;
    if (!prefs.begin(kNs, true)) {
        save();
        return;
    }
    struct Blob {
        uint32_t magic;
        uint8_t ver;
        uint8_t power;
        uint8_t air_idx;
        uint8_t channel;
        uint8_t hops;
        uint8_t role;
        uint8_t mesh;
        char node_name[32];
        char public_name[32];
        Slot groups[kUserGroups];
    } blob{};
    const size_t n = prefs.getBytes("cfg", &blob, sizeof blob);
    prefs.end();
    if (n != sizeof blob || blob.magic != kMagic || blob.ver != kVer) {
        save();
        return;
    }
    if (!isPowerStep(blob.power)) blob.power = nearestPower(blob.power);
    if (blob.air_idx > 7) blob.air_idx = 4;
    if (blob.channel < kChannelMin || blob.channel > kChannelMax) blob.channel = kDefaultChannel;
    if (blob.hops < 1 || blob.hops > kHopMax) blob.hops = kDefaultHopLimit;
    if (blob.role > static_cast<uint8_t>(NodeRole::ClientMute)) blob.role = 0;
    forceTerm(blob.node_name, sizeof blob.node_name);
    forceTerm(blob.public_name, sizeof blob.public_name);
    if (blob.node_name[0] == 0) {
        snprintf(blob.node_name, sizeof blob.node_name, "Node-%02u", static_cast<unsigned>(kNodeId));
    }
    if (blob.public_name[0] == 0) copyName(blob.public_name, sizeof blob.public_name, "Public");
    for (uint8_t i = 0; i < kUserGroups; ++i) forceTerm(blob.groups[i].name, sizeof blob.groups[i].name);

    power_ = blob.power;
    air_idx_ = blob.air_idx;
    channel_ = blob.channel;
    hops_ = blob.hops;
    role_ = static_cast<NodeRole>(blob.role);
    mesh_ = blob.mesh != 0;
    memcpy(node_name_, blob.node_name, sizeof node_name_);
    memcpy(public_name_, blob.public_name, sizeof public_name_);
    memcpy(groups_, blob.groups, sizeof groups_);
}

RadioCfg Store::radio() const {
    return RadioCfg{power_, air_idx_, channel_, hops_};
}

void Store::setRadio(const RadioCfg& cfg) {
    power_ = isPowerStep(cfg.power) ? cfg.power : nearestPower(cfg.power);
    air_idx_ = cfg.air_idx > 7 ? 4 : cfg.air_idx;
    channel_ = (cfg.channel < kChannelMin || cfg.channel > kChannelMax) ? kDefaultChannel : cfg.channel;
    hops_ = (cfg.hops < 1 || cfg.hops > kHopMax) ? kDefaultHopLimit : cfg.hops;
    save();
}

void Store::setRole(NodeRole role) {
    role_ = role;
    save();
}

void Store::setMesh(bool on) {
    mesh_ = on;
    save();
}

void Store::setNodeName(const char* name) {
    copyName(node_name_, sizeof node_name_, name);
    if (node_name_[0] == 0) {
        snprintf(node_name_, sizeof node_name_, "Node-%02u", static_cast<unsigned>(kNodeId));
    }
    save();
}

void Store::setPublicName(const char* name) {
    copyName(public_name_, sizeof public_name_, name);
    if (public_name_[0] == 0) copyName(public_name_, sizeof public_name_, "Public");
    save();
}

bool Store::groupUsed(uint8_t id) const {
    if (id < 1 || id > kUserGroups) return false;
    return groups_[id - 1].used != 0;
}

bool Store::groupKey(uint8_t id, uint8_t key[16]) const {
    if (!groupUsed(id)) return false;
    memcpy(key, groups_[id - 1].key, 16);
    return true;
}

void Store::groupName(uint8_t id, char out[32]) const {
    out[0] = 0;
    if (!groupUsed(id)) return;
    memcpy(out, groups_[id - 1].name, 32);
    out[31] = 0;
}

void Store::putGroup(uint8_t id, const uint8_t key[16], const char* name) {
    if (id < 1 || id > kUserGroups) return;
    Slot& s = groups_[id - 1];
    s.used = 1;
    memcpy(s.key, key, 16);
    if (name != nullptr) copyName(s.name, sizeof s.name, name);
    save();
}

void Store::clearGroup(uint8_t id) {
    if (id < 1 || id > kUserGroups) return;
    memset(&groups_[id - 1], 0, sizeof(Slot));
    save();
}

uint8_t Store::usedGroupCount() const {
    uint8_t n = 0;
    for (uint8_t i = 0; i < kUserGroups; ++i) {
        if (groups_[i].used) ++n;
    }
    return n;
}
