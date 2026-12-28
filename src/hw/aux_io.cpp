// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "hw/aux_io.h"

#ifdef ARDUINO
#include <Arduino.h>

static BuzzerState sBuzz;
static float       sLdrSmooth = -1.0f;
static uint32_t    sLastLdrMs = 0;
static uint16_t    sLastHwFreq = 0;
static bool        sBuzzAttached = false;

static void applyTone(uint16_t freq) {
    if (freq == sLastHwFreq) return;
    sLastHwFreq = freq;
    if (freq == 0) {
        if (sBuzzAttached) ledcWriteTone(BUZZER_PIN, 0);
        pinMode(BUZZER_PIN, OUTPUT);
        digitalWrite(BUZZER_PIN, LOW);
        return;
    }
    if (!sBuzzAttached) {
        sBuzzAttached = ledcAttach(BUZZER_PIN, 2000, 8);
    }
    ledcWriteTone(BUZZER_PIN, freq);
}

void aux_hw::beginLdr() {
    // Arduino-ESP32 3.x periman requires the pin to attach as ADC_ONESHOT
    // via an initial analogRead() before analogSetPinAttenuation() succeeds.
    (void)analogRead(LDR_PIN);
#if defined(LDR_USE_0DB) && LDR_USE_0DB
    analogSetPinAttenuation(LDR_PIN, ADC_0db);
#endif
    sLdrSmooth = -1.0f;
}

void aux_hw::begin() {
    beginLdr();
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);
}

int aux_hw::readLdrRaw() {
    uint32_t now = millis();
    if (sLdrSmooth < 0.0f || (now - sLastLdrMs) >= 60) {
        sLastLdrMs = now;
        // 8-sample trimmed mean rejects single-read ADC spikes and cabin flicker
        int sum = 0, lo = 4096, hi = -1;
        for (int i = 0; i < 8; i++) {
            int r = analogRead(LDR_PIN);
            sum += r;
            if (r < lo) lo = r;
            if (r > hi) hi = r;
        }
        float avg = (float)(sum - lo - hi) / 6.0f;
        if (sLdrSmooth < 0.0f) sLdrSmooth = avg;
        else sLdrSmooth += (avg - sLdrSmooth) * 0.22f;
    }
    return (int)(sLdrSmooth + 0.5f);
}

void aux_hw::triggerTestBeep(uint32_t nowMs) {
    sBuzz.unmute();
    sBuzz.enqueue(2400, 70, 0, 45, 2900, 110);
    uint16_t f = sBuzz.tick(nowMs, BUZZER_MODE_ALL, 0, 9000, false, false);
    applyTone(f);
}

void aux_hw::muteAlerts(uint32_t nowMs) {
    sBuzz.muteFor(nowMs, BUZZER_MUTE_MS);
    applyTone(0);
}

bool aux_hw::isMuted(uint32_t nowMs) {
    return sBuzz.isMuted(nowMs);
}

void aux_hw::tick(uint32_t nowMs, uint8_t buzzerMode, int rpm, int shiftRpm,
                  bool coolWarn, bool alertActive) {
    uint16_t f = sBuzz.tick(nowMs, buzzerMode, rpm, shiftRpm, coolWarn, alertActive);
    applyTone(f);
}
#endif
