#pragma once

#include <stdint.h>

// Compile with -D NODE_ID=n. The OLED shows this number.
#ifndef NODE_ID
#define NODE_ID 1
#endif

static_assert(NODE_ID >= 1 && NODE_ID <= 64, "NODE_ID must be 1..64");

static constexpr uint8_t kNodeId = static_cast<uint8_t>(NODE_ID);

// ASCII "lora-mgmt-key-01". Identical on every node. Not stored in NVS.
static constexpr uint8_t kMgmtKey[16] = {
    0x6c, 0x6f, 0x72, 0x61, 0x2d, 0x6d, 0x67, 0x6d,
    0x74, 0x2d, 0x6b, 0x65, 0x79, 0x2d, 0x30, 0x31};

// MeshCore public channel secret. Companion channel 0 reports this.
// On-air broadcast stays cleartext.
static constexpr uint8_t kPublicSecret[16] = {
    0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a,
    0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};

static constexpr uint8_t kMaxChannels = 8;   // companion slots 0..7
static constexpr uint8_t kUserGroups = 7;    // NVS groups, air ids 1..7
static constexpr uint8_t kMaxContacts = 64;  // nodes 1..64

static constexpr uint8_t kDefaultChannel = 0x12;  // 868.125 MHz
static constexpr uint8_t kChannelMin = 13;        // 863.125 MHz
static constexpr uint8_t kChannelMax = 19;        // 869.125 MHz
static constexpr uint32_t kDefaultAirBps = 9600;
static constexpr uint32_t kUsbBaud = 115200;
static constexpr uint8_t kDefaultPowerDbm = 21;
static constexpr uint8_t kDefaultHopLimit = 3;
static constexpr uint8_t kPowerSteps[4] = {21, 24, 27, 30};
