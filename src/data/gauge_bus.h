// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// The one place live values flow through. Any data source (simulator, serial,
// OBD, your own sensor code) publishes here; the UI only ever reads snapshots.
// Thread-safe: sources run in their own FreeRTOS task, the UI in loop().
#include <stdint.h>
#include "config.h"

enum Channel : uint8_t {
    CH_RPM = 0,     // rev/min
    CH_SPEED,       // km/h
    CH_COOLANT,     // °C
    CH_VOLTAGE,     // V
    CH_IAT,         // intake air °C
    CH_GEAR,        // 0 = neutral, 1..n; leave unpublished to let the UI estimate it
    CH_THROTTLE,    // 0..100 %, informational
    CH_AFR,         // air-fuel ratio; publish directly from a wideband/controller
    CH_HV_SOC,      // hybrid battery state of charge, %
    CH_HV_KW,       // hybrid battery power, kW: + = driving the motor, - = charging / regen
    CH_OIL,         // engine oil temperature °C (Mode 01 PID 5C)
    CH_MAP,         // manifold absolute pressure, kPa (Mode 01 PID 0B)
    CH_MAF,         // mass airflow rate, g/s (Mode 01 PID 10)
    CH_TIMING,      // ignition timing advance, degrees BTDC (Mode 01 PID 0E)
    CH_EGR,         // commanded exhaust-gas recirculation, % (Mode 01 PID 2C)
    CH_ENGINE_LOAD, // calculated engine load, % (Mode 01 PID 04)
    CH_FUEL_STATUS1,// fuel-system status, system 1 (Mode 01 PID 03)
    CH_FUEL_STATUS2,// fuel-system status, system 2 (Mode 01 PID 03)
    CH_STFT1,       // short-term fuel trim bank 1, %
    CH_LTFT1,       // long-term fuel trim bank 1, %
    CH_STFT2,       // short-term fuel trim bank 2, %
    CH_LTFT2,       // long-term fuel trim bank 2, %
    CH_O2_V1,       // oxygen sensor 1 voltage, V (Mode 01 PID 14)
    CH_LAMBDA1,     // wide-range oxygen sensor 1 lambda (Mode 01 PID 24)
    CH_FUEL_PRESS,  // relative fuel pressure, kPa (Mode 01 PID 0A)
    CH_PEDAL,       // accelerator pedal position D, % (Mode 01 PID 49)
    CH_BARO,        // barometric pressure, kPa (Mode 01 PID 33)
    CH_AMBIENT,     // ambient air temperature, °C (Mode 01 PID 46)
    CH_FUEL_RATE,   // engine fuel rate, L/h (Mode 01 PID 5E)
    CH_CACT,        // charge air cooler / intercooler temperature, °C (Mode 01 PID 77)
    CH_ATF,         // transmission ATF temperature, °C (OEM TCU)
    CH_FUEL_LEVEL,  // fuel tank level, % (Mode 01 PID 2F)
    CH_COUNT
};

enum class Link : uint8_t {
    Idle,        // source not started / waiting for first data
    Connecting,  // e.g. Bluetooth pairing, ELM init
    Live,        // real data flowing
    Simulated,   // simulator
    Error,       // adapter missing, ECU not answering …
};

struct GaugeSnapshot {
    float    value[CH_COUNT];
    uint32_t stamp[CH_COUNT];   // millis() of last publish, 0 = never
    Link     link;
    char     linkMsg[12];       // short status for the status bar, "" = none
};

enum HvProfile : uint8_t {
    HV_PROF_AUTO = 0,
    HV_PROF_TOY_G3,
    HV_PROF_TOY_TNGA,
    HV_PROF_TOY_G2,
    HV_PROF_HYU_KIA,
    HV_PROF_STD_OBD,
    HV_PROF_COUNT
};

struct HvBatteryState {
    uint32_t stamp = 0;
    uint8_t  activeProf = 0;     // 0 = probing, 1..4 = detected HvProfile
    bool     hasSoc = false;
    bool     hasPack = false;
    bool     hasTemp = false;
    bool     hasBlocks = false;
    float    soc = 0.0f;         // %
    float    packV = 0.0f;       // V
    float    packA = 0.0f;       // A (+ discharge, - regen)
    float    packKw = 0.0f;      // kW
    float    tempC[3] = {};      // °C
    uint8_t  tempCount = 0;
    float    tempMax = 0.0f;
    int8_t   fanLvl = -1;        // 0..6, -1 = unknown
    uint8_t  blockCount = 0;     // up to 14 blocks
    float    blockV[14] = {};
    float    minV = 0.0f;
    float    maxV = 0.0f;
    float    deltaV = 0.0f;
    uint8_t  minIdx = 0;         // 1-based weakest block/cell
    uint8_t  maxIdx = 0;         // 1-based strongest block/cell
};

enum DpfProfile : uint8_t {
    DPF_PROF_AUTO = 0,
    DPF_PROF_RENAULT,
    DPF_PROF_VAG_TDI,
    DPF_PROF_MAZDA,
    DPF_PROF_FORD,
    DPF_PROF_OPEL,
    DPF_PROF_TOYOTA,
    DPF_PROF_STD_OBD,
    DPF_PROF_COUNT
};

struct DpfState {
    uint32_t stamp = 0;
    uint8_t  activeProf = 0;    // 0 = probing, 1..4 = detected DpfProfile
    bool     hasSoot = false;
    bool     hasDiffP = false;
    bool     hasTemp = false;
    bool     hasDist = false;
    bool     regenActive = false;
    float    sootG = 0.0f;      // calculated soot mass, g
    float    sootMeasG = 0.0f;  // measured soot mass, g (optional, VAG)
    bool     hasMeas = false;
    float    sootPct = 0.0f;    // 0..100 %
    float    diffMbar = 0.0f;   // differential pressure, mbar (1 kPa = 10 mbar)
    float    tempC = 0.0f;      // DPF exhaust temp, °C
    float    distKm = 0.0f;     // km since last regeneration
#ifdef EDITH_BMW_SCAN_TEST
    static constexpr int BMW_SCAN_N = 12;
    char     bmwRaw[BMW_SCAN_N][18] = {};
    uint16_t bmwHitMask = 0;
#endif
};

// Channels the ELM327 poller only refreshes once per rest slot — one request per 6-request
// cycle, so ~14-35 s depending on the measured round trip (see the [obd] bus line). Everything
// else rides the hot slots (throttle, load, speed) or is RPM. Keep this in step with kHot[]
// and kRest[] in obd_source.cpp: a channel listed fast here but polled as rest there blinks
// between its value and "--".
inline bool isSlowChannel(Channel ch) {
    switch (ch) {
        case CH_MAP: case CH_MAF: case CH_TIMING: case CH_PEDAL:
        case CH_COOLANT: case CH_OIL: case CH_IAT: case CH_VOLTAGE:
        case CH_STFT1: case CH_LTFT1: case CH_STFT2: case CH_LTFT2:
        case CH_O2_V1: case CH_LAMBDA1: case CH_FUEL_PRESS: case CH_FUEL_RATE:
        case CH_FUEL_LEVEL:
        case CH_AFR:      // derived from λ (or the O2 voltage), so it can only ever be as
                          // fresh as the slow PID that republishes it
        case CH_EGR: case CH_BARO: case CH_AMBIENT:
        case CH_FUEL_STATUS1: case CH_FUEL_STATUS2:
        case CH_HV_SOC: case CH_HV_KW:
        case CH_CACT: case CH_ATF:
            return true;
        default:
            return false;
    }
}

inline bool channelFresh(const GaugeSnapshot &s, Channel ch, uint32_t now) {
    if (s.stamp[ch] == 0) return false;
    if (now <= s.stamp[ch]) return true;
    const uint32_t limit = isSlowChannel(ch) ? DATA_STALE_SLOW_MS : DATA_STALE_FAST_MS;
    return (now - s.stamp[ch]) < limit;
}

namespace bus {
void     publish(Channel ch, float v);
void     setLink(Link l, const char *msg = "");
void     clear();                          // forget all values (on source switch)
void     snapshot(GaugeSnapshot &out);
void     publishHv(const HvBatteryState &st);
void     hvSnapshot(HvBatteryState &out);
void     clearHv();
void     publishDpf(const DpfState &st);
void     dpfSnapshot(DpfState &out);
void     clearDpf();
uint32_t nowMs();
uint32_t ageMs(Channel ch);                  // ms since that channel's last publish, UINT32_MAX if never
}
