#pragma once

#include "flood_logic.h"

#include <stddef.h>
#include <stdint.h>

struct UiView {
    bool mesh;
    NodeRole role;
    bool usb;
    bool ble;
};

class Ui {
public:
    void begin();
    void poll(const UiView& view);
    void showUser(const char* text, size_t len);
    uint16_t batteryMv() const;

private:
    void draw(const UiView& view);

    bool ok_ = false;
    bool dirty_ = true;
    uint32_t last_draw_ = 0;
    char lines_[4][22]{};
};
