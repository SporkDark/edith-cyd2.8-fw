// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/service_tracker.h"
#include <Preferences.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint32_t kSvcMagic   = 0x53564331u; // "SVC1"
constexpr uint16_t kSvcVersion = 1;
constexpr uint32_t kSoonKm     = 500;
constexpr uint32_t kMaxMeters  = 200000000u;  // 200,000 km cap per item

const char *const kNames[SVC_COUNT] = {
    "ENG OIL", "GEAR OIL", "AIR FLT", "TIRE/BRK"
};

const uint32_t kDefaultIntervals[SVC_COUNT] = {
    10000u, 40000u, 20000u, 10000u
};

const uint8_t kDefaultEnabled[SVC_COUNT] = { 1, 1, 0, 0 };

const uint32_t kIntervalPresets[] = {
    5000u, 7000u, 8000u, 10000u, 15000u, 20000u, 30000u, 40000u, 50000u, 60000u
};
constexpr int kPresetCount = (int)(sizeof kIntervalPresets / sizeof kIntervalPresets[0]);

} // namespace

void ServiceTracker::setDefaults() {
    memset(&store_, 0, sizeof store_);
    store_.magic = kSvcMagic;
    store_.version = kSvcVersion;
    for (int i = 0; i < SVC_COUNT; i++) {
        store_.items[i].intervalKm = kDefaultIntervals[i];
        store_.items[i].enabled    = kDefaultEnabled[i];
    }
}

void ServiceTracker::begin() {
    setDefaults();
    Preferences p;
    if (p.begin("svc", true)) {
        if (p.isKey("data") && p.getBytesLength("data") == sizeof(SvcStore)) {
            SvcStore tmp;
            if (p.getBytes("data", &tmp, sizeof(tmp)) == sizeof(tmp) &&
                tmp.magic == kSvcMagic && tmp.version == kSvcVersion) {
                for (int i = 0; i < SVC_COUNT; i++) {
                    if (tmp.items[i].intervalKm < 1000u || tmp.items[i].intervalKm > 200000u) {
                        tmp.items[i].intervalKm = kDefaultIntervals[i];
                    }
                    if (tmp.items[i].usedMeters > kMaxMeters) tmp.items[i].usedMeters = kMaxMeters;
                    tmp.items[i].enabled = tmp.items[i].enabled ? 1 : 0;
                }
                store_ = tmp;
            }
        }
        p.end();
    }
    lastMs_ = 0;
    fracMeters_ = 0.0f;
    engFracMs_ = 0;
    unsavedMeters_ = 0;
    unsavedEngSec_ = 0;
    stopMs_ = 0;
    wasRunning_ = false;
    startupChecked_ = false;
}

void ServiceTracker::save() {
    Preferences p;
    if (p.begin("svc", false)) {
        p.putBytes("data", &store_, sizeof(store_));
        p.end();
    }
    unsavedMeters_ = 0;
    unsavedEngSec_ = 0;
}

void ServiceTracker::update(bool liveRealObd, uint32_t nowMs, int rpm, float rawSpeedKmh) {
    if (!liveRealObd) {
        if (wasRunning_ && (unsavedMeters_ >= 50u || unsavedEngSec_ >= 60u)) {
            save();
        }
        wasRunning_ = false;
        stopMs_ = 0;
        lastMs_ = 0;
        return;
    }

    uint32_t dtMs = (lastMs_ && nowMs > lastMs_) ? (nowMs - lastMs_) : 0;
    lastMs_ = nowMs;
    if (dtMs == 0 || dtMs > 1500u) return;

    if (rawSpeedKmh >= 1.0f && rawSpeedKmh <= 300.0f) {
        fracMeters_ += (rawSpeedKmh / 3.6f) * ((float)dtMs / 1000.0f);
        if (fracMeters_ >= 1.0f) {
            uint32_t whole = (uint32_t)fracMeters_;
            fracMeters_ -= (float)whole;
            store_.totalMeters += whole;
            for (int i = 0; i < SVC_COUNT; i++) {
                if (store_.items[i].enabled && store_.items[i].usedMeters < kMaxMeters) {
                    uint32_t nxt = store_.items[i].usedMeters + whole;
                    store_.items[i].usedMeters = (nxt > kMaxMeters) ? kMaxMeters : nxt;
                }
            }
            unsavedMeters_ += whole;
        }
    }

    if (rpm >= 400) {
        wasRunning_ = true;
        stopMs_ = 0;
        engFracMs_ += dtMs;
        if (engFracMs_ >= 1000u) {
            uint32_t sec = engFracMs_ / 1000u;
            engFracMs_ %= 1000u;
            store_.totalEngSec += sec;
            unsavedEngSec_ += sec;
        }
    } else if (wasRunning_) {
        stopMs_ += dtMs;
        if (stopMs_ >= 3000u) {
            wasRunning_ = false;
            stopMs_ = 0;
            if (unsavedMeters_ >= 50u || unsavedEngSec_ >= 60u) {
                save();
            }
        }
    }

    if (unsavedMeters_ >= 1000u) {
        save();
    }
}

void ServiceTracker::toggleEnabled(int idx) {
    if (idx < 0 || idx >= SVC_COUNT) return;
    store_.items[idx].enabled = store_.items[idx].enabled ? 0 : 1;
    save();
}

void ServiceTracker::stepInterval(int idx, int delta) {
    if (idx < 0 || idx >= SVC_COUNT) return;
    uint32_t cur = store_.items[idx].intervalKm;
    int pos = 0;
    for (int i = 0; i < kPresetCount; i++) {
        if (kIntervalPresets[i] == cur) { pos = i; break; }
        if (kIntervalPresets[i] > cur) { pos = i; break; }
        pos = i;
    }
    int step = (delta >= 0) ? 1 : (kPresetCount - 1);
    pos = (pos + step) % kPresetCount;
    store_.items[idx].intervalKm = kIntervalPresets[pos];
    save();
}

void ServiceTracker::adjustUsedKm(int idx, int deltaKm) {
    if (idx < 0 || idx >= SVC_COUNT) return;
    int64_t nextM = (int64_t)store_.items[idx].usedMeters + (int64_t)deltaKm * 1000LL;
    if (nextM < 0) nextM = 0;
    if (nextM > (int64_t)kMaxMeters) nextM = (int64_t)kMaxMeters;
    store_.items[idx].usedMeters = (uint32_t)nextM;
    save();
}

void ServiceTracker::markServiced(int idx) {
    if (idx < 0 || idx >= SVC_COUNT) return;
    store_.items[idx].usedMeters = 0;
    store_.items[idx].resetCount++;
    store_.items[idx].enabled = 1;
    save();
}

const char *ServiceTracker::itemName(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT) return "";
    return kNames[idx];
}

const SvcItem &ServiceTracker::item(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT) return store_.items[0];
    return store_.items[idx];
}

uint32_t ServiceTracker::usedKm(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT) return 0;
    return store_.items[idx].usedMeters / 1000u;
}

int32_t ServiceTracker::remainingKm(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT) return 0;
    return (int32_t)store_.items[idx].intervalKm - (int32_t)(store_.items[idx].usedMeters / 1000u);
}

float ServiceTracker::progress(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT || store_.items[idx].intervalKm == 0) return 0.0f;
    float p = (float)store_.items[idx].usedMeters / ((float)store_.items[idx].intervalKm * 1000.0f);
    if (p < 0.0f) return 0.0f;
    if (p > 1.0f) return 1.0f;
    return p;
}

SvcStatus ServiceTracker::status(int idx) const {
    if (idx < 0 || idx >= SVC_COUNT || !store_.items[idx].enabled) return SVC_OFF;
    int32_t rem = remainingKm(idx);
    if (rem <= 0) return SVC_DUE;
    if (rem <= (int32_t)kSoonKm) return SVC_SOON;
    return SVC_OK;
}

SvcStatus ServiceTracker::worstStatus(int *worstIdx) const {
    SvcStatus worst = SVC_OFF;
    int32_t minRem = 0x7FFFFFFF;
    int best = -1;
    for (int i = 0; i < SVC_COUNT; i++) {
        SvcStatus st = status(i);
        if (st == SVC_OFF) continue;
        int32_t rem = remainingKm(i);
        if (st > worst || (st == worst && rem < minRem)) {
            worst = st;
            minRem = rem;
            best = i;
        }
    }
    if (worstIdx) *worstIdx = best;
    return worst;
}

uint32_t ServiceTracker::totalKm() const {
    return store_.totalMeters / 1000u;
}

uint32_t ServiceTracker::totalEngHours() const {
    return store_.totalEngSec / 3600u;
}

bool ServiceTracker::checkStartupReminder(bool liveRealObd, int rpm, char *outMsg, size_t outSz) {
    if (startupChecked_ || !liveRealObd || rpm < 600) return false;
    startupChecked_ = true;
    int idx = -1;
    SvcStatus st = worstStatus(&idx);
    if (st < SVC_SOON || idx < 0) return false;
    if (outMsg && outSz) {
        if (st == SVC_DUE) {
            snprintf(outMsg, outSz, "SVC DUE: %s!", itemName(idx));
        } else {
            snprintf(outMsg, outSz, "SVC SOON: %s %dKM", itemName(idx), (int)remainingKm(idx));
        }
    }
    return true;
}
