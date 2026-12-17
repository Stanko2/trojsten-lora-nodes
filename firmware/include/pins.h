#pragma once

#include <stdint.h>

// LOLIN32 Lite GPIO map. hardware/pinout_and_fit.md is the same wiring.
// E22 RXD is driven by the ESP32 UART2 TX pin. E22 TXD drives UART2 RX.

static constexpr uint8_t kPinE22Tx = 17;
static constexpr uint8_t kPinE22Rx = 16;
static constexpr uint8_t kPinM0 = 32;
static constexpr uint8_t kPinM1 = 33;
static constexpr uint8_t kPinAux = 34;
static constexpr uint8_t kPinSda = 19;
static constexpr uint8_t kPinScl = 23;
static constexpr uint8_t kPinBatt = 35;
