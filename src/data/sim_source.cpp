// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/sim_source.h"
#include <Arduino.h>
#include <math.h>
#include "config.h"
#include "data/gauge_bus.h"

static const float kGearUp[GEAR_COUNT]   = GEAR_RATIOS;   // 1st..6th, same table the gear estimate uses
static const float kTotalReduction       = PRIMARY_REDUCTION * FINAL_DRIVE_RATIO;
static const float kTireCirc             = TIRE_CIRC_M;

static const float REV_LO      = 3000.0f;   // where each gear starts
static const float GEAR_TIME_S = 3.5f;      // wide-open run per gear
static const float GEARS_SIM   = 4.0f;      // 1st..4th, then lift and coast
static const float COAST_S     = 5.0f;
static const float CYCLE_S     = GEARS_SIM * GEAR_TIME_S + COAST_S + 4.0f;

void SimSource::begin() {
    startMs_ = millis();
    bus::clear();
    bus::setLink(Link::Simulated, "SIM");
}

void SimSource::poll() {
    float cycle = fmodf((millis() - startMs_) / 1000.0f, CYCLE_S);
    float revHi = (float)scale_;
    float runEnd = GEARS_SIM * GEAR_TIME_S;

    int   gear;
    float rpm;
    if (cycle < runEnd) {                      // power on through the gears
        gear = (int)(cycle / GEAR_TIME_S) + 1;
        float f = (cycle - (gear - 1) * GEAR_TIME_S) / GEAR_TIME_S;
        rpm = REV_LO + (revHi - REV_LO) * f;
    } else if (cycle < runEnd + COAST_S) {     // lift: engine braking in 4th
        float f = (cycle - runEnd) / COAST_S;
        gear = 4;
        rpm = revHi * 0.66f - (revHi * 0.66f - 2200.0f) * f;
    } else {                                   // back in the pit, idling
        gear = 0;
        rpm = 1100.0f + 150.0f * sinf(cycle);
    }

    // Speed follows from the gear table, so the dash reads like a real run.
    float speed = (gear > 0)
        ? rpm / (kGearUp[gear - 1] * kTotalReduction) * kTireCirc * 0.06f
        : 0.0f;

    bool flatOut = (cycle < runEnd);
    bus::publish(CH_RPM, rpm);
    bus::publish(CH_SPEED, speed);
    bus::publish(CH_GEAR, (float)gear);
    bus::publish(CH_THROTTLE, flatOut ? 100.0f : (gear ? 4.0f : 0.0f));
    bus::publish(CH_PEDAL, flatOut ? 100.0f : (gear ? 8.0f : 0.0f));
    // The sim carries a wideband, so it publishes the λ the dash derives AFR from — that
    // keeps the bench on the "AFR" label instead of the narrowband "AFR~" estimate.
    const float simAfr = flatOut ? 11.8f + 0.4f * sinf(cycle * 2.0f) : 14.7f;
    bus::publish(CH_LAMBDA1, simAfr / AFR_STOICH);
    bus::publish(CH_AFR, simAfr);
    bus::publish(CH_MAP, flatOut ? 101.0f : 38.0f + 18.0f * sinf(cycle));
    // Bench stress so the alert popups can be seen: the run overheats past the
    // 130 °C default coolant alert, and the idle phase holds 11.5 V long enough
    // for the 2 s battery debounce — both recover before the cycle repeats, so
    // the popups latch AND clear on their own.
    float coolant;
    if (flatOut) {
        coolant = 86.0f + 50.0f * (cycle / runEnd);               // 86 -> 136 °C
    } else if (cycle < runEnd + COAST_S) {
        coolant = 136.0f - 32.0f * ((cycle - runEnd) / COAST_S);  // 136 -> 104 °C
    } else {
        coolant = 102.5f + 1.5f * sinf(cycle);                    // parked, cool again
    }
    bus::publish(CH_COOLANT, coolant);
    bus::publish(CH_IAT, 34.0f + 4.0f * sinf(cycle * 0.33f));
    bus::publish(CH_OIL, 78.0f + 6.0f * sinf(cycle * 0.21f));
    float volt = 13.6f + 0.3f * sinf(cycle * 0.5f);
    const float idleStart = runEnd + COAST_S;
    if (cycle >= idleStart && cycle < idleStart + 3.5f) volt = 11.5f;  // battery dip at idle
    bus::publish(CH_VOLTAGE, volt);
    bus::publish(CH_BARO, 99.5f);
    bus::publish(CH_AMBIENT, 28.0f + 2.0f * sinf(cycle * 0.11f));
    bus::publish(CH_FUEL_RATE, flatOut ? 21.0f + 3.0f * sinf(cycle) : (gear ? 2.5f : 0.8f));
    bus::publish(CH_FUEL_LEVEL, 64.0f);

    // Simulate a Toyota Prius Gen 3 (ZVW30) 14-block HV battery pack
    HvBatteryState hv;
    hv.activeProf = HV_PROF_TOY_G3;
    hv.hasSoc = true;
    hv.hasPack = true;
    hv.hasTemp = true;
    hv.hasBlocks = true;
    hv.soc = 60.0f + 4.5f * sinf(cycle * 0.25f);
    hv.packA = flatOut ? 42.0f : (gear ? -18.0f : 2.5f);
    hv.blockCount = 14;
    float mn = 99.0f, mx = 0.0f, sum = 0.0f;
    uint8_t mnI = 1, mxI = 1;
    for (int i = 0; i < 14; i++) {
        float dip = (i == 7) ? (flatOut ? -0.22f : -0.11f) : 0.02f * sinf(cycle * 0.7f + i * 0.6f);
        float bv = 15.48f + dip;
        hv.blockV[i] = bv;
        sum += bv;
        if (bv < mn) { mn = bv; mnI = (uint8_t)(i + 1); }
        if (bv > mx) { mx = bv; mxI = (uint8_t)(i + 1); }
    }
    hv.packV = sum;
    hv.packKw = hv.packV * hv.packA / 1000.0f;
    hv.minV = mn;
    hv.maxV = mx;
    hv.deltaV = mx - mn;
    hv.minIdx = mnI;
    hv.maxIdx = mxI;
    hv.tempCount = 3;
    hv.tempC[0] = 33.5f + 0.4f * sinf(cycle * 0.1f);
    hv.tempC[1] = 35.4f + 0.6f * sinf(cycle * 0.12f);
    hv.tempC[2] = 34.0f + 0.3f * sinf(cycle * 0.09f);
    hv.tempMax = hv.tempC[1];
    hv.fanLvl = 2;
    bus::publishHv(hv);
    bus::publish(CH_HV_SOC, hv.soc);
    bus::publish(CH_HV_KW, hv.packKw);

    // Simulate a Renault dCi Diesel DPF state
    DpfState dpf;
    dpf.activeProf = DPF_PROF_RENAULT;
    dpf.hasSoot = true;
    dpf.hasDiffP = true;
    dpf.hasTemp = true;
    dpf.hasDist = true;
    dpf.sootG = 18.4f + 0.3f * sinf(cycle * 0.1f);
    dpf.sootPct = (dpf.sootG / 35.0f) * 100.0f;
    dpf.diffMbar = flatOut ? 44.0f + 6.0f * sinf(cycle) : (gear ? 18.0f : 9.0f);
    dpf.tempC = flatOut ? 545.0f : 318.0f + 12.0f * sinf(cycle * 0.2f);
    dpf.regenActive = (dpf.tempC >= 520.0f);
    dpf.distKm = 342.0f;
    bus::publishDpf(dpf);

    // Intercooler Charge Air Cooler Temp (0177) + Transmission ATF Temp (Isuzu 4JJ3)
    bus::publish(CH_CACT, 38.0f + (flatOut ? 14.0f : 3.5f) + 2.0f * sinf(cycle * 0.3f));
    bus::publish(CH_ATF, 76.0f + 8.0f * sinf(cycle * 0.15f));
}
