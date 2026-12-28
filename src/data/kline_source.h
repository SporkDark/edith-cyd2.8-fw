// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Direct Wired K-Line Data Source (scaffold — not wired into main.cpp yet).
// Designed for ESP32 hardware UART + external K-Line transceiver (L9637D / MC33660 / SI9241A).
// Zero RAM/CPU impact when not enabled as the active DataSource.
//
// Target profiles:
//   - KLINE_PROF_HONDA_4P   : Honda Moto 4-pin DLC (10,400 baud, Wave/PCX/Click/Forza/CBR)
//   - KLINE_PROF_SMART_187K : Smart Brabus Roadster 2004 (187,500 baud @ 20 Hz, Tom's spec TBD)
//   - KLINE_PROF_STD_KWP    : Generic ISO 14230 / KWP2000 (10,400 baud)

#include "data/source.h"
#include <stdint.h>
#include <stddef.h>

#ifndef KLINE_UART_NUM
#define KLINE_UART_NUM 2        // HardwareSerial(2) on ESP32
#endif
#ifndef KLINE_RX_PIN
#define KLINE_RX_PIN   22       // CYD 2.8" CN1 spare GPIO (override in platformio.ini)
#endif
#ifndef KLINE_TX_PIN
#define KLINE_TX_PIN   27       // CYD 2.8" CN1 spare GPIO (override in platformio.ini)
#endif

enum KlineProfile : uint8_t {
    KLINE_PROF_HONDA_4P = 0,
    KLINE_PROF_SMART_187K,
    KLINE_PROF_STD_KWP,
    KLINE_PROF_COUNT
};

// Honda K-Line two's-complement checksum: (0x100 - (sum of bytes)) & 0xFF
inline uint8_t klineHondaChecksum(const uint8_t *buf, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; i++) sum += buf[i];
    return (uint8_t)((0x100u - (sum & 0xFFu)) & 0xFFu);
}

class KlineSource : public DataSource {
public:
    const char *name() const override;
    void begin() override;
    void end() override;
    void poll() override;

    void setProfile(KlineProfile p) { profile_ = p; }
    KlineProfile profile() const { return profile_; }
    bool live() const { return state_ == KL_RUN; }

private:
    enum State : uint8_t {
        KL_IDLE = 0,
        KL_INIT_PULSE,
        KL_WAKE,
        KL_RUN,
        KL_BACKOFF
    };

    KlineProfile profile_   = KLINE_PROF_HONDA_4P;
    State        state_     = KL_IDLE;
    uint32_t     stateMs_   = 0;
    uint32_t     lastPollMs_= 0;
    uint8_t      fails_     = 0;
    bool         active_    = false;

    void startUart(uint32_t baud);
    void stopUart();
    void pollHonda4p(uint32_t nowMs);
    void pollSmart187k(uint32_t nowMs);
    void pollStdKwp(uint32_t nowMs);
};
