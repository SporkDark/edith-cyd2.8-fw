// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Lightweight on-device anomaly scoring engine ("TinyML / Smart Anomaly Alert").
// Zero dynamic allocation, <250 B RAM, computes rolling thermal surge, alternator/battery
// health (critical for PowerShift TCM), lean-under-load, and clutch slip signatures.
#include <stdint.h>

enum AiLevel : uint8_t {
    AI_OK = 0,
    AI_ADVISORY,
    AI_CRITICAL
};

enum AiCode : uint8_t {
    AI_NONE = 0,
    AI_COOLANT_HIGH,
    AI_OIL_HIGH,
    AI_HEAT_SURGE,
    AI_ALT_WEAK,
    AI_BATT_SAG,
    AI_LEAN_LOAD,
    AI_CLUTCH_SLIP,
    AI_WEAK_CRANK
};

enum CrankGrade : uint8_t {
    CRANK_NONE = 0,
    CRANK_GOOD,    // >= 10.8 V
    CRANK_WEAK,    // 10.0 - 10.79 V
    CRANK_REPLACE  // < 10.0 V
};

class AnomalyAI {
public:
    void reset();
    void setSavedCrank(float v);
    void update(bool stale, uint32_t nowMs, int rpm, int speed,
                bool hasCool, float coolC,
                bool hasOil,  float oilC,
                bool hasBatt, float battV,
                bool hasThr, float thrPct,
                bool hasLoad, float loadPct,
                bool hasAfr, float afr,
                int alertTemp, float lowVolt,
                int rpmScale = 6000, bool hasBoost = false, float boostBar = 0.0f,
                bool hasFuelLph = false, float fuelLph = 0.0f);

    uint8_t     healthScore() const { return healthScore_; }
    uint8_t     ecoScore() const { return ecoScore_; }
    const char *ecoStyle() const;
    AiLevel     level() const { return level_; }
    AiCode      code() const { return code_; }
    const char *message() const { return msg_; }
    float       heatRatePer10s() const { return heatRate10s_; }
    float       minVoltSeen() const { return minVolt_; }
    float       anomalyScore() const { return risk_; }
    float       lastCrankVolt() const { return lastCrankVolt_; }
    CrankGrade  crankGrade() const { return crankGrade_; }
    bool        consumeCrankEvent(float *outVolt, CrankGrade *outGrade);

    // Trip summary metrics
    bool        tripActive() const { return tripDistKm_ >= 0.05f || tripDriveMs_ >= 10000; }
    float       tripDistKm() const { return tripDistKm_; }
    float       tripFuelL() const { return tripFuelL_; }
    float       tripAvgKml() const { return (tripFuelL_ >= 0.01f && tripDistKm_ >= 0.05f) ? (tripDistKm_ / tripFuelL_) : 0.0f; }
    uint32_t    tripDriveMs() const { return tripDriveMs_; }
    int         tripMaxSpeed() const { return tripMaxSpeed_; }
    float       tripMaxBoost() const { return tripMaxBoost_; }
    bool        tripHasBoost() const { return tripHasBoost_; }
    float       tripMaxCoolC() const { return tripMaxCoolC_; }
    float       tripMinVolt() const { return tripMinVolt_; }
    uint8_t     tripMinHealth() const { return tripMinHealth_; }
    bool        consumeTripStopSummary(float *outDistKm, uint8_t *outEco, int *outMaxSpd);
    void        resetTrip();

private:
    static constexpr int WIN_N = 16; // ~8 seconds at 500 ms interval

    enum CrankState : uint8_t {
        CS_IDLE = 0,
        CS_ENGINE_OFF,
        CS_CRANKING,
        CS_RUNNING
    };

    struct Sample {
        uint32_t ms;
        float    coolC;
        int16_t  rpm;
        int16_t  speed;
        bool     hasCool;
    };

    Sample   win_[WIN_N] = {};
    uint8_t  head_ = 0;
    uint8_t  count_ = 0;
    uint32_t lastSampleMs_ = 0;
    uint32_t lastUpdateMs_ = 0;
    bool     wasStale_ = true;

    uint32_t coolHighMs_ = 0;
    uint32_t oilHighMs_ = 0;
    uint32_t altLowMs_ = 0;
    uint32_t battSagMs_ = 0;
    uint32_t leanMs_ = 0;
    uint32_t slipMs_ = 0;
    uint32_t holdUntilMs_ = 0;

    float    minVolt_ = 99.9f;
    float    heatRate10s_ = 0.0f;
    float    risk_ = 0.0f;
    uint8_t  healthScore_ = 100;
    AiLevel  level_ = AI_OK;
    AiCode   code_ = AI_NONE;
    char     msg_[28] = "ALL SENSORS NOMINAL";

    CrankState crankState_ = CS_IDLE;
    CrankGrade crankGrade_ = CRANK_NONE;
    float      restBattV_ = 12.6f;
    float      crankMinVolt_ = 99.9f;
    float      lastCrankVolt_ = 0.0f;
    uint32_t   crankStartMs_ = 0;
    uint32_t   crankZeroRpmMs_ = 0;
    uint32_t   stopConfirmMs_ = 0;
    bool       crankEventPending_ = false;

    // Eco / Driving style state
    float      prevThr_ = 0.0f;
    bool       hasPrevThr_ = false;
    float      ecoScoreF_ = 100.0f;
    uint8_t    ecoScore_ = 100;

    // Trip summary state
    float      tripDistKm_ = 0.0f;
    float      tripFuelL_ = 0.0f;
    uint32_t   tripDriveMs_ = 0;
    int        tripMaxSpeed_ = 0;
    float      tripMaxBoost_ = -9.9f;
    bool       tripHasBoost_ = false;
    float      tripMaxCoolC_ = 0.0f;
    float      tripMinVolt_ = 99.9f;
    uint8_t    tripMinHealth_ = 100;
    uint32_t   parkedSinceMs_ = 0;
    bool       tripSummaryEmitted_ = false;
    bool       tripSummaryPending_ = false;
};
