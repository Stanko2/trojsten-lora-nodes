#include "ble_link.h"
#include "node.h"
#include "pins.h"
#include "radio.h"
#include "store.h"
#include "ui.h"
#include "usb_link.h"

#include <Arduino.h>

static Store g_store;
static Radio g_radio;
static Node g_node;
static Ui g_ui;
static UsbLink g_usb;
static BleLink g_ble;

static void onRecv(const InboxItem& item) {
    g_usb.pushRecv(item);
    if (g_ble.connected()) g_ble.notifyWaiting();
}

static void onDisplay(const char* text, size_t len) { g_ui.showUser(text, len); }

void setup() {
    pinMode(kPinM0, OUTPUT);
    pinMode(kPinM1, OUTPUT);
    digitalWrite(kPinM0, LOW);
    digitalWrite(kPinM1, LOW);
    g_store.begin();
    g_radio.begin(g_store.radio());
    g_node.begin(g_store, g_radio);
    g_ui.begin();
    g_ble.begin();
    g_usb.begin();
    g_node.setRecvFn(onRecv);
    g_node.setDisplayFn(onDisplay);
}

void loop() {
    g_radio.poll();
    g_node.poll();
    g_usb.poll(g_node, g_ui, g_ble.connected());
    g_ble.poll(g_node, g_ui);
    const UiView view{g_store.meshOn(), g_store.role(), g_usb.hostUp(), g_ble.connected()};
    g_ui.poll(view);
}
