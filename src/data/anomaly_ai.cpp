// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/anomaly_ai.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

float clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

CrankGrade gradeForCrank(float v) {
    if (v <= 5.0f) return CRANK_NONE;
    if (v >= 10.8f) return CRANK_GOOD;
    if (v >= 10.0f) return CRANK_WEAK;
    return CRANK_REPLACE;
}

const char *msgFor(AiCode c) {
    switch (c) {
        case AI_COOLANT_HIGH: return "AI: COOLANT HIGH";
        case AI_OIL_HIGH:     return "AI: OIL TEMP HIGH";
        case AI_HEAT_SURGE:   return "AI: FAST HEAT RISE";
        case AI_ALT_WEAK:     return "AI: ALT WEAK";
        case AI_BATT_SAG:     return "AI: LOW BATT";
        case AI_LEAN_LOAD:    return "AI: LEAN UNDER LOAD";
        case AI_CLUTCH_SLIP:  return "AI: CLUTCH SLIP?";
        case AI_WEAK_CRANK:   return "AI: WEAK CRANK BATT";
        default:              return "ALL SENSORS NOMINAL";
    }
}

void formatMsg(char *out, size_t sz, AiCode c, float coolC, float oilC,
               float battV, float heatRate10s, float crankV, CrankGrade cg) {
    switch (c) {
        case AI_COOLANT_HIGH: snprintf(out, sz, "AI: COOLANT %dC", (int)lroundf(coolC)); break;
        case AI_OIL_HIGH:     snprintf(out, sz, "AI: OIL HOT %dC", (int)lroundf(oilC)); break;
        case AI_BATT_SAG:     snprintf(out, sz, "AI: LOW BATT %.1fV", (double)battV); break;
        case AI_HEAT_SURGE:   snprintf(out, sz, "AI: HEAT RISE %+.1fC", (double)heatRate10s); break;
        case AI_ALT_WEAK:     snprintf(out, sz, "AI: ALT WEAK %.1fV", (double)battV); break;
        case AI_WEAK_CRANK:   snprintf(out, sz, cg == CRANK_REPLACE ? "AI: BAD CRANK %.1fV" : "AI: WEAK CRANK %.1fV", (double)crankV); break;
        default:              strlcpy(out, msgFor(c), sz); break;
    }
}

} // namespace

void AnomalyAI::setSavedCrank(float v) {
    lastCrankVolt_ = (v > 5.0f && v < 20.0f) ? v : 0.0f;
    crankGrade_ = gradeForCrank(lastCrankVolt_);
}

bool AnomalyAI::consumeCrankEvent(float *outVolt, CrankGrade *outGrade) {
    if (!crankEventPending_) return false;
    crankEventPending_ = false;
    if (outVolt) *outVolt = lastCrankVolt_;
    if (outGrade) *outGrade = crankGrade_;
    return true;
}

const char *AnomalyAI::ecoStyle() const {
    if (ecoScore_ >= 82) return "SMOOTH";
    if (ecoScore_ >= 58) return "BALANCED";
    return "SPIRITED";
}

bool AnomalyAI::consumeTripStopSummary(float *outDistKm, uint8_t *outEco, int *outMaxSpd) {
    if (!tripSummaryPending_) return false;
    tripSummaryPending_ = false;
    if (outDistKm) *outDistKm = tripDistKm_;
    if (outEco)    *outEco    = ecoScore_;
    if (outMaxSpd) *outMaxSpd = tripMaxSpeed_;
    return true;
}

void AnomalyAI::resetTrip() {
    tripDistKm_ = 0.0f;
    tripFuelL_ = 0.0f;
    tripDriveMs_ = 0;
    tripMaxSpeed_ = 0;
    tripMaxBoost_ = -9.9f;
    tripHasBoost_ = false;
    tripMaxCoolC_ = 0.0f;
    tripMinVolt_ = 99.9f;
    tripMinHealth_ = 100;
    parkedSinceMs_ = 0;
    tripSummaryEmitted_ = false;
    tripSummaryPending_ = false;
    prevThr_ = 0.0f;
    hasPrevThr_ = false;
    ecoScoreF_ = 100.0f;
    ecoScore_ = 100;
}

void AnomalyAI::reset() {
    memset(win_, 0, sizeof win_);
    head_ = 0;
    count_ = 0;
    lastSampleMs_ = 0;
    lastUpdateMs_ = 0;
    wasStale_ = true;
    coolHighMs_ = 0;
    oilHighMs_ = 0;
    altLowMs_ = 0;
    battSagMs_ = 0;
    leanMs_ = 0;
    slipMs_ = 0;
    holdUntilMs_ = 0;
    minVolt_ = 99.9f;
    heatRate10s_ = 0.0f;
    risk_ = 0.0f;
    healthScore_ = 100;
    level_ = AI_OK;
    code_ = AI_NONE;
    strlcpy(msg_, msgFor(AI_NONE), sizeof msg_);
    crankState_ = CS_IDLE;
    restBattV_ = 12.6f;
    crankMinVolt_ = 99.9f;
    crankStartMs_ = 0;
    crankZeroRpmMs_ = 0;
    stopConfirmMs_ = 0;
    crankEventPending_ = false;
    resetTrip();
}

void AnomalyAI::update(bool stale, uint32_t nowMs, int rpm, int speed,
                       bool hasCool, float coolC,
                       bool hasOil,  float oilC,
                       bool hasBatt, float battV,
                       bool hasThr, float thrPct,
                       bool hasLoad, float loadPct,
                       bool hasAfr, float afr,
                       int alertTemp, float lowVolt,
                       int rpmScale, bool hasBoost, float boostBar,
                       bool hasFuelLph, float fuelLph) {
    if (stale) {
        wasStale_ = true;
        coolHighMs_ = oilHighMs_ = altLowMs_ = battSagMs_ = leanMs_ = slipMs_ = 0;
        if ((int32_t)(nowMs - holdUntilMs_) >= 0) {
            level_ = AI_OK;
            code_ = AI_NONE;
            strlcpy(msg_, "LINK IDLE", sizeof msg_);
        }
        lastUpdateMs_ = nowMs;
        return;
    }

    if (wasStale_) {
        wasStale_ = false;
        head_ = 0;
        count_ = 0;
        coolHighMs_ = oilHighMs_ = 0;
        lastSampleMs_ = 0;
        lastUpdateMs_ = nowMs;
        holdUntilMs_ = 0;
        level_ = AI_OK;
        code_ = AI_NONE;
        strlcpy(msg_, msgFor(AI_NONE), sizeof msg_);
        crankState_ = CS_IDLE;
        restBattV_ = 12.6f;
        crankMinVolt_ = 99.9f;
        crankStartMs_ = 0;
        crankZeroRpmMs_ = 0;
        stopConfirmMs_ = 0;
        crankEventPending_ = false;
    }

    uint32_t dtMs = (lastUpdateMs_ && nowMs > lastUpdateMs_) ? (nowMs - lastUpdateMs_) : 0;
    if (dtMs > 1000) dtMs = 1000;
    lastUpdateMs_ = nowMs;

    // 1. Track minimum valid battery voltage seen this session
    bool validBatt = (hasBatt && battV > 5.0f);
    if (validBatt && battV < minVolt_) {
        minVolt_ = battV;
    }

    // 1b. Per-start Min Crank Voltage detector
    bool crankWeakTrigger = false;
    switch (crankState_) {
        case CS_IDLE:
            if (rpm >= 600) {
                crankState_ = CS_RUNNING;
                stopConfirmMs_ = 0;
            } else if (rpm >= 120) {
                crankState_ = CS_CRANKING;
                crankMinVolt_ = validBatt ? battV : 99.9f;
                crankStartMs_ = nowMs;
                crankZeroRpmMs_ = 0;
            } else if (validBatt) {
                crankState_ = CS_ENGINE_OFF;
                restBattV_ = battV;
                crankMinVolt_ = battV;
                crankStartMs_ = nowMs;
                crankZeroRpmMs_ = 0;
            }
            break;

        case CS_ENGINE_OFF:
            if (rpm >= 600) {
                if (validBatt && battV < restBattV_ - 0.55f && battV < 11.8f) {
                    lastCrankVolt_ = battV;
                    crankGrade_ = gradeForCrank(lastCrankVolt_);
                    crankEventPending_ = true;
                    crankWeakTrigger = (crankGrade_ == CRANK_WEAK || crankGrade_ == CRANK_REPLACE);
                }
                crankState_ = CS_RUNNING;
                stopConfirmMs_ = 0;
            } else if ((rpm >= 120 && rpm < 600) ||
                       (validBatt && restBattV_ >= 11.4f && (restBattV_ - battV) >= 0.60f && battV < 11.8f)) {
                crankState_ = CS_CRANKING;
                crankMinVolt_ = validBatt ? battV : restBattV_;
                crankStartMs_ = nowMs;
                crankZeroRpmMs_ = 0;
            } else if (validBatt && rpm < 120 && battV >= 11.4f) {
                restBattV_ = restBattV_ * 0.9f + battV * 0.1f;
            }
            break;

        case CS_CRANKING:
            if (validBatt && battV < crankMinVolt_) crankMinVolt_ = battV;
            if (rpm >= 600) {
                if (crankMinVolt_ < 20.0f) {
                    lastCrankVolt_ = crankMinVolt_;
                    crankGrade_ = gradeForCrank(lastCrankVolt_);
                    crankEventPending_ = true;
                    crankWeakTrigger = (crankGrade_ == CRANK_WEAK || crankGrade_ == CRANK_REPLACE);
                }
                crankState_ = CS_RUNNING;
                stopConfirmMs_ = 0;
            } else {
                if (rpm < 120 && (!validBatt || battV >= 11.8f)) {
                    crankZeroRpmMs_ += dtMs;
                } else {
                    crankZeroRpmMs_ = 0;
                }
                if (crankZeroRpmMs_ >= 1500 || (nowMs - crankStartMs_) >= 12000) {
                    crankState_ = CS_ENGINE_OFF;
                    if (validBatt && battV >= 11.4f) restBattV_ = battV;
                }
            }
            break;

        case CS_RUNNING:
            if (rpm < 250) {
                stopConfirmMs_ += dtMs;
                if (stopConfirmMs_ >= 1500) {
                    crankState_ = CS_ENGINE_OFF;
                    restBattV_ = validBatt ? battV : 12.6f;
                    crankMinVolt_ = restBattV_;
                    crankZeroRpmMs_ = 0;
                }
            } else {
                stopConfirmMs_ = 0;
            }
            break;
    }

    // 2. Accumulate rolling 2 Hz circular window (~8s) for slope/slip inference
    if (lastSampleMs_ == 0 || (nowMs - lastSampleMs_) >= 500) {
        lastSampleMs_ = nowMs;
        win_[head_] = { nowMs, coolC, (int16_t)rpm, (int16_t)speed, hasCool };
        head_ = (uint8_t)((head_ + 1) % WIN_N);
        if (count_ < WIN_N) count_++;

        // Compute coolant heat-rise slope across window (C / 10s)
        float oldCool = 0.0f;
        uint32_t oldMs = 0;
        bool foundOld = false;
        for (int i = 0; i < count_; i++) {
            uint8_t idx = (uint8_t)((head_ + WIN_N - count_ + i) % WIN_N);
            if (win_[idx].hasCool) {
                oldCool = win_[idx].coolC;
                oldMs = win_[idx].ms;
                foundOld = true;
                break;
            }
        }
        if (hasCool && foundOld && nowMs > oldMs + 1500) {
            float dtSec = (float)(nowMs - oldMs) / 1000.0f;
            heatRate10s_ = ((coolC - oldCool) / dtSec) * 10.0f;
        } else {
            heatRate10s_ = 0.0f;
        }

        // Compare against sample ~1-2s ago for clutch slip detection
        if (count_ >= 3) {
            uint8_t prevIdx = (uint8_t)((head_ + WIN_N - 3) % WIN_N);
            uint32_t spanMs = nowMs - win_[prevIdx].ms;
            if (spanMs >= 800 && spanMs <= 2500) {
                float spanSec = (float)spanMs / 1000.0f;
                float dRpmPerS = (float)(rpm - win_[prevIdx].rpm) / spanSec;
                float dSpdPerS = (float)(speed - win_[prevIdx].speed) / spanSec;
                bool underThr = (hasThr && thrPct >= 35.0f) || (hasLoad && loadPct >= 55.0f);
                if (speed >= 20 && underThr && dRpmPerS >= 700.0f && dSpdPerS <= 1.2f) {
                    slipMs_ += 500;
                } else {
                    slipMs_ = (slipMs_ >= 250) ? (slipMs_ - 250) : 0;
                }
            }
        }
    }

    // 3. Duration accumulators anchored to user SETUP thresholds (coolant, oil, batt, alternator, lean)
    if (hasCool && coolC >= (float)alertTemp) coolHighMs_ += dtMs;
    else coolHighMs_ = (coolHighMs_ > dtMs) ? (coolHighMs_ - dtMs) : 0;

    if (hasOil && oilC >= 130.0f) oilHighMs_ += dtMs;
    else oilHighMs_ = (oilHighMs_ > dtMs) ? (oilHighMs_ - dtMs) : 0;

    if (crankState_ == CS_CRANKING) battSagMs_ = 0;
    else if (validBatt && battV < lowVolt) battSagMs_ += dtMs;
    else battSagMs_ = (battSagMs_ > dtMs) ? (battSagMs_ - dtMs) : 0;

    float altMin = fmaxf(13.0f, lowVolt + 0.8f);
    if (rpm >= 1000 && validBatt && battV < altMin) altLowMs_ += dtMs;
    else altLowMs_ = (altLowMs_ > dtMs) ? (altLowMs_ - dtMs) : 0;

    bool highLoad = (hasThr && thrPct >= 70.0f) || (hasLoad && loadPct >= 80.0f);
    if (hasAfr && afr > 15.2f && rpm >= 3000 && highLoad) leanMs_ += dtMs;
    else leanMs_ = (leanMs_ > dtMs) ? (leanMs_ - dtMs) : 0;

    // 4. Evaluate unified AI anomaly & threshold triggers (priority order)
    float surgeFloor = (float)alertTemp - 18.0f;
    if (surgeFloor < 85.0f) surgeFloor = 85.0f;
    bool coolHigh  = hasCool && (coolHighMs_ >= 800 || coolC >= (float)(alertTemp + 3));
    bool oilHigh   = hasOil  && (oilHighMs_  >= 800 || oilC  >= 133.0f);
    bool heatSurge = hasCool && (
        (coolC >= surgeFloor && ((speed >= 20 && heatRate10s_ >= 1.8f) || heatRate10s_ >= 2.8f)) ||
        (coolC >= (float)(alertTemp - 5) && heatRate10s_ >= 1.2f));
    bool battSag   = (battSagMs_ >= 1500);
    bool altWeak   = (altLowMs_  >= 4000);
    bool leanHot   = (leanMs_    >= 2500);
    bool slip      = (slipMs_    >= 1500);

    AiCode  newCode  = AI_NONE;
    AiLevel newLevel = AI_OK;
    if (coolHigh) {
        newCode  = AI_COOLANT_HIGH;
        newLevel = AI_CRITICAL;
    } else if (oilHigh) {
        newCode  = AI_OIL_HIGH;
        newLevel = AI_CRITICAL;
    } else if (battSag) {
        newCode  = AI_BATT_SAG;
        newLevel = AI_CRITICAL;
    } else if (heatSurge) {
        newCode  = AI_HEAT_SURGE;
        newLevel = (hasCool && coolC >= (float)alertTemp) ? AI_CRITICAL : AI_ADVISORY;
    } else if (leanHot) {
        newCode  = AI_LEAN_LOAD;
        newLevel = AI_ADVISORY;
    } else if (slip) {
        newCode  = AI_CLUTCH_SLIP;
        newLevel = AI_ADVISORY;
    } else if (altWeak) {
        newCode  = AI_ALT_WEAK;
        newLevel = AI_ADVISORY;
    }

    // Hold triggered anomaly banner with live telemetry values (8 s weak crank, 3 s otherwise)
    if (crankWeakTrigger && newLevel < AI_CRITICAL) {
        code_ = AI_WEAK_CRANK;
        level_ = (crankGrade_ == CRANK_REPLACE) ? AI_CRITICAL : AI_ADVISORY;
        holdUntilMs_ = nowMs + 8000;
        formatMsg(msg_, sizeof msg_, AI_WEAK_CRANK, coolC, oilC, battV, heatRate10s_, lastCrankVolt_, crankGrade_);
    } else if (newCode != AI_NONE) {
        if (newLevel >= level_ || newCode == code_ || (int32_t)(nowMs - holdUntilMs_) >= 0) {
            code_ = newCode;
            level_ = newLevel;
            holdUntilMs_ = nowMs + 3000;
            formatMsg(msg_, sizeof msg_, newCode, coolC, oilC, battV, heatRate10s_, lastCrankVolt_, crankGrade_);
        }
    } else if ((int32_t)(nowMs - holdUntilMs_) >= 0) {
        code_ = AI_NONE;
        level_ = AI_OK;
        strlcpy(msg_, msgFor(AI_NONE), sizeof msg_);
    }

    // 5. Compact logistic risk model -> healthScore_ (0..100), anchored to user SETUP limits
    float fTemp  = hasCool ? clamp01((coolC - surgeFloor) / 20.0f) : 0.0f;
    float fOil   = hasOil  ? clamp01((oilC - 110.0f) / 22.0f) : 0.0f;
    float fSlope = clamp01(heatRate10s_ / 3.5f);
    float fVolt  = validBatt ? clamp01((13.0f - battV) / (13.0f - (lowVolt - 0.3f))) : 0.0f;
    float fLean  = clamp01((float)leanMs_ / 2500.0f);
    float fSlip  = clamp01((float)slipMs_ / 1500.0f);

    float z = -2.2f + 2.8f * fTemp + 2.6f * fOil + 2.4f * fSlope + 3.0f * fVolt + 2.2f * fLean + 2.2f * fSlip;
    risk_ = 1.0f / (1.0f + expf(-z));
    int score = 100 - (int)lroundf(risk_ * 100.0f);
    if (score < 0) score = 0;
    if (score > 100) score = 100;
    healthScore_ = (uint8_t)score;

    // 6. Eco / Driving Style Score (0..100%)
    if (dtMs > 0 && rpm >= 600 && speed >= 5) {
        float dtSec = (float)dtMs * 0.001f;
        float scale = (rpmScale >= 4000) ? (float)rpmScale : 6000.0f;
        float rpmRatio = (float)rpm / scale;
        float penRpm  = clamp01((rpmRatio - 0.50f) / 0.35f) * 42.0f;
        float penLoad = hasLoad ? clamp01((loadPct - 62.0f) / 35.0f) * 28.0f : 0.0f;
        float penJerk = 0.0f;
        if (hasThr) {
            if (hasPrevThr_ && dtSec > 0.005f) {
                float dThr = fabsf(thrPct - prevThr_) / dtSec;
                penJerk = clamp01((dThr - 25.0f) / 90.0f) * 30.0f;
            }
            prevThr_ = thrPct;
            hasPrevThr_ = true;
        }
        float instEco = 100.0f - (penRpm + penLoad + penJerk);
        if (instEco < 0.0f) instEco = 0.0f;
        float alphaEco = clamp01(dtSec / 6.0f);
        ecoScoreF_ += (instEco - ecoScoreF_) * alphaEco;
        int es = (int)lroundf(ecoScoreF_);
        if (es < 0) es = 0;
        if (es > 100) es = 100;
        ecoScore_ = (uint8_t)es;
    }

    // 7. Trip Summary Accumulator + Auto-Stop Summary Trigger
    if (dtMs > 0 && rpm >= 400) {
        tripDriveMs_ += dtMs;
        if (speed >= 2) {
            tripDistKm_ += (float)speed * ((float)dtMs / 3600000.0f);
        }
        if (hasFuelLph && fuelLph > 0.05f && fuelLph < 120.0f) {
            tripFuelL_ += fuelLph * ((float)dtMs / 3600000.0f);
        }
        if (speed > tripMaxSpeed_) tripMaxSpeed_ = speed;
        if (hasBoost) {
            if (!tripHasBoost_ || boostBar > tripMaxBoost_) {
                tripMaxBoost_ = boostBar;
                tripHasBoost_ = true;
            }
        }
        if (hasCool && coolC > tripMaxCoolC_) tripMaxCoolC_ = coolC;
        if (validBatt && crankState_ != CS_CRANKING && battV < tripMinVolt_) tripMinVolt_ = battV;
        if (healthScore_ < tripMinHealth_) tripMinHealth_ = healthScore_;
    }
    if (speed >= 5) {
        parkedSinceMs_ = 0;
        if (tripDistKm_ >= 0.30f) tripSummaryEmitted_ = false;
    } else if (!tripSummaryEmitted_ && tripDistKm_ >= 0.30f && tripDriveMs_ >= 30000) {
        if (parkedSinceMs_ == 0) parkedSinceMs_ = nowMs;
        else if (nowMs - parkedSinceMs_ >= 8000) {
            tripSummaryEmitted_ = true;
            tripSummaryPending_ = true;
        }
    }
}
