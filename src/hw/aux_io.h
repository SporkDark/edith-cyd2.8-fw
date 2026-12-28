// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Hardware + pure logic for CYD onboard LDR auto-brightness (GPIO34)
// and speaker/buzzer alerts (GPIO26 -> SC8002B amp / JST "SPEAK").
// Pure math functions are header-visible and Arduino-free so native tests can verify them.
#include <stdint.h>
#include <math.h>
#include "config.h"

// Map raw 12-bit ADC reading from LDR to target backlight percentage [minPct..maxPct].
// Note: on CYD 2432S028R, the LDR pulls toward GND when lit, so brighter ambient light
// produces a LOWER raw ADC value (LDR_BRIGHT_RAW < LDR_DARK_RAW), though we support
// either polarity smoothly.
inline int ldrMapBrightness(int rawAdc, int minPct, int maxPct,
                            int darkRaw = LDR_DARK_RAW, int brightRaw = LDR_BRIGHT_RAW) {
    if (minPct < 5) minPct = 5;
    if (maxPct > 100) maxPct = 100;
    if (minPct > maxPct) minPct = maxPct;
    if (darkRaw == brightRaw) return maxPct;
    float f;
    if (darkRaw > brightRaw) {
        f = (float)(darkRaw - rawAdc) / (float)(darkRaw - brightRaw);
    } else {
        f = (float)(rawAdc - darkRaw) / (float)(brightRaw - darkRaw);
    }
    if (f < 0.0f) f = 0.0f;
    if (f > 1.0f) f = 1.0f;
    return minPct + (int)(f * (float)(maxPct - minPct) + 0.5f);
}

// Normalized light position 0.0 (dark) .. 1.0 (bright sun) for plotting on the S2 curve.
inline float ldrNormalizedLight(int rawAdc, int darkRaw = LDR_DARK_RAW, int brightRaw = LDR_BRIGHT_RAW) {
    if (darkRaw == brightRaw) return 0.5f;
    float f = (darkRaw > brightRaw)
        ? (float)(darkRaw - rawAdc) / (float)(darkRaw - brightRaw)
        : (float)(rawAdc - darkRaw) / (float)(brightRaw - darkRaw);
    if (f < 0.0f) return 0.0f;
    if (f > 1.0f) return 1.0f;
    return f;
}

// Perceptual ambient light [0.0 dark .. 1.0 bright] (expands NiceMCU GT36516 shade range).
inline float ldrPerceivedLight(int rawAdc, int darkRaw = LDR_DARK_RAW, int brightRaw = LDR_BRIGHT_RAW) {
    float light = ldrNormalizedLight(rawAdc, darkRaw, brightRaw);
#if defined(BOARD_NICEMCU28)
    float dark = 1.0f - light;
    return 1.0f - sqrtf(dark);
#else
    return light;
#endif
}

inline int ldrMapAutoBrightness(int rawAdc, int minPct, int maxPct,
                                int darkRaw = LDR_DARK_RAW, int brightRaw = LDR_BRIGHT_RAW) {
    if (minPct < 5) minPct = 5;
    if (maxPct > 100) maxPct = 100;
    if (minPct > maxPct) minPct = maxPct;
    float light = ldrPerceivedLight(rawAdc, darkRaw, brightRaw);
    return minPct + (int)(light * (float)(maxPct - minPct) + 0.5f);
}

// Buzzer state machine (pure, testable without hardware).
struct BuzzerState {
    bool     shiftArmed = true;     // re-arms when rpm drops 300 below shift point
    bool     warnBeeped = false;    // beeps once per entry into coolant warn zone
    uint32_t lastAlertMs = 0;       // repeats alert pattern every 4000 ms
    uint32_t muteUntilMs = 0;       // non-zero while user tapped W2 banner to mute

    // Non-blocking tone sequencer (up to 4 steps of {freqHz, durationMs})
    struct Step { uint16_t freq; uint16_t durMs; };
    Step     queue[4] = {};
    uint8_t  qHead = 0, qCount = 0;
    uint32_t stepEndMs = 0;
    uint16_t currentFreq = 0;

    bool isMuted(uint32_t nowMs) const {
        return muteUntilMs != 0 && (int32_t)(muteUntilMs - nowMs) > 0;
    }

    void muteFor(uint32_t nowMs, uint32_t durMs = BUZZER_MUTE_MS) {
        muteUntilMs = nowMs + durMs;
        if (muteUntilMs == 0) muteUntilMs = 1;
        qHead = qCount = 0;
        currentFreq = 0;
    }

    void unmute() { muteUntilMs = 0; }

    void enqueue(uint16_t f1, uint16_t d1, uint16_t f2 = 0, uint16_t d2 = 0,
                 uint16_t f3 = 0, uint16_t d3 = 0, uint16_t f4 = 0, uint16_t d4 = 0) {
        qHead = 0; qCount = 0; stepEndMs = 0;
        if (d1) queue[qCount++] = {f1, d1};
        if (d2) queue[qCount++] = {f2, d2};
        if (d3) queue[qCount++] = {f3, d3};
        if (d4) queue[qCount++] = {f4, d4};
    }

    // Update state from vehicle conditions and advance the non-blocking tone queue.
    // Returns the frequency (Hz) that should be output right now (0 = silent).
    uint16_t tick(uint32_t nowMs, uint8_t mode, int rpm, int shiftRpm,
                  bool coolWarn, bool alertActive) {
        if (mode == BUZZER_MODE_OFF) {
            qHead = qCount = 0;
            currentFreq = 0;
            return 0;
        }

        // 1. Shift chirp (2700 Hz 60 ms) when crossing shiftRpm; re-arm below shiftRpm - 300
        if (rpm < shiftRpm - 300) shiftArmed = true;
        if (mode >= BUZZER_MODE_ALL && shiftArmed && rpm >= shiftRpm && shiftRpm > 0) {
            shiftArmed = false;
            if (!isMuted(nowMs) && qCount == 0) {
                enqueue(2700, 60);
            }
        }

        // 2. Coolant soft warn (two short beeps once on entry)
        if (!coolWarn) warnBeeped = false;
        else if (!warnBeeped) {
            warnBeeped = true;
            if (!isMuted(nowMs) && qCount == 0) {
                enqueue(2200, 70, 0, 50, 2200, 70);
            }
        }

        // 3. Critical alert (coolant/battery latched): double beep + long tone every 4 s
        if (!alertActive) {
            lastAlertMs = 0;
            muteUntilMs = 0;   // auto-clear mute once the fault itself clears
        } else if (!isMuted(nowMs)) {
            if (lastAlertMs == 0 || (nowMs - lastAlertMs) >= 4000) {
                lastAlertMs = nowMs ? nowMs : 1;
                enqueue(2600, 90, 0, 60, 2600, 90, 1950, 220);
            }
        }

        // Advance tone queue
        if (qHead < qCount) {
            if (stepEndMs == 0) {
                currentFreq = queue[qHead].freq;
                stepEndMs = nowMs + queue[qHead].durMs;
            } else if ((int32_t)(nowMs - stepEndMs) >= 0) {
                qHead++;
                if (qHead < qCount) {
                    currentFreq = queue[qHead].freq;
                    stepEndMs = nowMs + queue[qHead].durMs;
                } else {
                    qHead = qCount = 0;
                    stepEndMs = 0;
                    currentFreq = 0;
                }
            }
        } else {
            currentFreq = 0;
        }
        return currentFreq;
    }
};

namespace aux_hw {
void     begin();
void     beginLdr();
int      readLdrRaw();              // smoothed 12-bit ADC on GPIO34
void     triggerTestBeep(uint32_t nowMs);
void     muteAlerts(uint32_t nowMs);
bool     isMuted(uint32_t nowMs);
void     tick(uint32_t nowMs, uint8_t buzzerMode, int rpm, int shiftRpm,
              bool coolWarn, bool alertActive);
}
