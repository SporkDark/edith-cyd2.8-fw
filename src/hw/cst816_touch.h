// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// CST816D / CST816S I2C capacitive touch driver (used on NiceMCU_32S_dev2.0 2.8" IPS).
#include <stdint.h>

class Cst816Touch {
public:
    Cst816Touch(int sda, int scl, int irqPin, uint8_t addr = 0x15);
    void     begin();
    bool     Pressed();
    uint16_t X() const { return x_; }
    uint16_t Y() const { return y_; }
    uint16_t RawX() const { return rawX_; }
    uint16_t RawY() const { return rawY_; }

private:
    int      sda_, scl_, irqPin_;
    uint8_t  addr_;
    uint16_t x_ = 0, y_ = 0, rawX_ = 0, rawY_ = 0;
    bool     pressed_ = false;
    uint32_t lastPollMs_ = 0;
    uint32_t lastSeenMs_ = 0;
};
