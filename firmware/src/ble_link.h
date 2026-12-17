#pragma once

#include <stddef.h>
#include <stdint.h>

class Node;
class Ui;

// MeshCore companion on the Nordic UART service. One frame per GATT operation.
// Writes are queued and handled from the main loop.
class BleLink {
public:
    void begin();
    void poll(Node& node, Ui& ui);
    bool connected() const { return connected_; }
    void notifyWaiting();
    void pushCmd(const uint8_t* data, size_t len);
    void setConnected(bool on);

private:
    void notify(const uint8_t* data, size_t len);
    void sendContacts(Node& node);
    void sendSelf(Node& node);
    void sendDeviceInfo();
    void handle(Node& node, Ui& ui, const uint8_t* data, size_t len);

    struct Cmd {
        uint16_t len;
        uint8_t data[244];
    };

    volatile bool connected_ = false;
    bool contacts_ = false;
    uint8_t contact_next_ = 1;
    uint32_t contact_ms_ = 0;
    bool reboot_ = false;
    uint32_t reboot_at_ = 0;

    Cmd queue_[6]{};
    uint8_t q_head_ = 0;
    uint8_t q_count_ = 0;
};
