#include "ui.h"

#include "node_config.h"
#include "pins.h"

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <Wire.h>
#include <stdio.h>
#include <string.h>

static Adafruit_SSD1306 oled(128, 64, &Wire, -1);

static const char* roleShort(NodeRole role) {
    switch (role) {
    case NodeRole::Router:
        return "Router";
    case NodeRole::Repeater:
        return "Rpt";
    case NodeRole::RouterLate:
        return "Late";
    case NodeRole::ClientMute:
        return "Mute";
    case NodeRole::Client:
    default:
        return "Client";
    }
}

uint16_t Ui::batteryMv() const {
    const uint32_t adc = analogRead(kPinBatt);
    return static_cast<uint16_t>((adc * 6600u) / 4095u);
}

void Ui::begin() {
    Wire.begin(kPinSda, kPinScl);
    Wire.setClock(400000);
    Wire.setTimeOut(20);
    analogReadResolution(12);
    analogSetPinAttenuation(kPinBatt, ADC_11db);
    ok_ = oled.begin(SSD1306_SWITCHCAPVCC, 0x3C, false, false);
    if (!ok_) return;
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);
    oled.setTextWrap(false);
    dirty_ = true;
}

void Ui::showUser(const char* text, size_t len) {
    memset(lines_, 0, sizeof lines_);
    if (text == nullptr) len = 0;
    size_t line = 0;
    size_t col = 0;
    for (size_t i = 0; i < len && line < 4; ++i) {
        const char c = text[i];
        if (c == '\n' || c == '\r' || col == 21) {
            if (c == '\n' || c == '\r') {
                if (line + 1 < 4) ++line;
                else break;
                col = 0;
                continue;
            }
            if (line + 1 >= 4) break;
            ++line;
            col = 0;
        }
        if (c < 32) continue;
        lines_[line][col++] = c;
    }
    dirty_ = true;
}

void Ui::draw(const UiView& view) {
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);
    char head[24];
    snprintf(head, sizeof head, "%02u MESH %s %s", static_cast<unsigned>(kNodeId), view.mesh ? "ON" : "OFF",
             roleShort(view.role));
    oled.print(head);

    const uint16_t mv = batteryMv();
    oled.setCursor(0, 12);
    char batt[12];
    snprintf(batt, sizeof batt, "%u.%02uV", static_cast<unsigned>(mv / 1000u),
             static_cast<unsigned>((mv % 1000u) / 10u));
    oled.print(batt);

    int fill = 0;
    if (mv > 3000) fill = static_cast<int>((mv - 3000) * 36 / 1200);
    if (fill < 0) fill = 0;
    if (fill > 36) fill = 36;
    oled.drawRect(52, 12, 38, 8, SSD1306_WHITE);
    if (fill > 0) oled.fillRect(53, 13, fill, 6, SSD1306_WHITE);

    auto mark = [&](int x, char c, bool on) {
        if (on) {
            oled.fillRect(x, 11, 9, 10, SSD1306_WHITE);
            oled.setTextColor(SSD1306_BLACK);
        } else {
            oled.setTextColor(SSD1306_WHITE);
        }
        oled.setCursor(x + 1, 12);
        oled.print(c);
        oled.setTextColor(SSD1306_WHITE);
    };
    mark(108, 'U', view.usb);
    mark(118, 'B', view.ble);

    for (int i = 0; i < 4; ++i) {
        oled.setCursor(0, 24 + i * 10);
        oled.print(lines_[i]);
    }
    oled.display();
}

void Ui::poll(const UiView& view) {
    if (!ok_) return;
    const uint32_t now = millis();
    if (!dirty_ && static_cast<uint32_t>(now - last_draw_) < 250u) return;
    draw(view);
    dirty_ = false;
    last_draw_ = now;
}
