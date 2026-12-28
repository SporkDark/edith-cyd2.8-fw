// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "hw/cst816_touch.h"
#include <Arduino.h>
#include <Wire.h>

namespace {
constexpr uint8_t kTouchDataReg = 0x02;
} // namespace

Cst816Touch::Cst816Touch(int sda, int scl, int irqPin, uint8_t addr)
    : sda_(sda), scl_(scl), irqPin_(irqPin), addr_(addr) {}

void Cst816Touch::begin() {
    if (irqPin_ >= 0) pinMode(irqPin_, INPUT);
    Wire.begin(sda_, scl_, 400000);
}

bool Cst816Touch::Pressed() {
    uint32_t now = millis();
    if (now - lastPollMs_ < 6) return pressed_;
    lastPollMs_ = now;

    Wire.beginTransmission(addr_);
    Wire.write(kTouchDataReg);
    if (Wire.endTransmission(false) != 0) {
        if (pressed_ && (now - lastSeenMs_) < 18) return true;
        pressed_ = false;
        return false;
    }

    if (Wire.requestFrom(addr_, (uint8_t)5) != 5) {
        while (Wire.available() > 0) Wire.read();
        if (pressed_ && (now - lastSeenMs_) < 18) return true;
        pressed_ = false;
        return false;
    }

    uint8_t pkt[5] = {};
    for (int i = 0; i < 5; i++) pkt[i] = (uint8_t)Wire.read();

    if (pkt[0] == 0) {
        if (pressed_ && (now - lastSeenMs_) < 18) return true;
        pressed_ = false;
        return false;
    }

    lastSeenMs_ = now;

    uint16_t rx = (uint16_t)(((pkt[1] & 0x0F) << 8) | pkt[2]);
    uint16_t ry = (uint16_t)(((pkt[3] & 0x0F) << 8) | pkt[4]);
    if (rx > 239) rx = 239;
    if (ry > 319) ry = 319;
    rawX_ = rx;
    rawY_ = ry;

    // Convert 240x320 portrait coordinates to rotation(1) 320x240 landscape.
    x_ = rawY_;
    y_ = (uint16_t)(239 - rawX_);

    if (!pressed_) {
        Serial.printf("[touch] CST816 raw=(%u,%u) -> scr=(%u,%u)\n", rawX_, rawY_, x_, y_);
    }
    pressed_ = true;
    return true;
}
