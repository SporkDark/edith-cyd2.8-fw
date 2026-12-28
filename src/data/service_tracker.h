// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// User-configurable vehicle maintenance & service reminder tracker.
// Integrates distance (km) and engine hours from live real OBD only (ignores SIM),
// stores state in NVS ("svc" blob) with flash-safe +1 km / engine-stop wear protection.
#include <stddef.h>
#include <stdint.h>

static constexpr int SVC_COUNT = 4;

enum SvcStatus : uint8_t {
    SVC_OFF = 0,
    SVC_OK,
    SVC_SOON,
    SVC_DUE
};

struct SvcItem {
    uint32_t intervalKm;
    uint32_t usedMeters;
    uint16_t resetCount;
    uint8_t  enabled;
    uint8_t  pad;
};

class ServiceTracker {
public:
    void begin();
    void save();
    void update(bool liveRealObd, uint32_t nowMs, int rpm, float rawSpeedKmh);

    void toggleEnabled(int idx);
    void stepInterval(int idx, int delta);
    void adjustUsedKm(int idx, int deltaKm);
    void markServiced(int idx);

    const char    *itemName(int idx) const;
    const SvcItem &item(int idx) const;
    uint32_t       usedKm(int idx) const;
    int32_t        remainingKm(int idx) const;
    float          progress(int idx) const;
    SvcStatus      status(int idx) const;
    SvcStatus      worstStatus(int *worstIdx = nullptr) const;
    uint32_t       totalKm() const;
    uint32_t       totalEngHours() const;
    bool           checkStartupReminder(bool liveRealObd, int rpm, char *outMsg, size_t outSz);

private:
    struct SvcStore {
        uint32_t magic;
        uint16_t version;
        uint16_t reserved;
        uint32_t totalMeters;
        uint32_t totalEngSec;
        SvcItem  items[SVC_COUNT];
    };

    SvcStore store_ = {};
    uint32_t lastMs_ = 0;
    float    fracMeters_ = 0.0f;
    uint32_t engFracMs_ = 0;
    uint32_t unsavedMeters_ = 0;
    uint32_t unsavedEngSec_ = 0;
    uint32_t stopMs_ = 0;
    bool     wasRunning_ = false;
    bool     startupChecked_ = false;

    void setDefaults();
};
