#pragma once

#include "node.h"

#include <stdint.h>

class Ui;

class UsbLink {
public:
    void begin();
    void poll(Node& node, Ui& ui, bool ble_up);
    void pushRecv(const InboxItem& item);
    bool hostUp() const;

private:
    void sendFrame(uint8_t type, const uint8_t* payload, uint16_t len);
    void sendErr(uint8_t code, uint8_t cmd);
    void handle(Node& node, Ui& ui, bool ble_up, uint8_t type, const uint8_t* payload, uint16_t len);

    uint8_t state_ = 0;
    uint8_t type_ = 0;
    uint16_t need_ = 0;
    uint16_t got_ = 0;
    uint8_t buf_[4 + 192]{};
    bool host_seen_ = false;
    uint32_t host_ms_ = 0;
};
