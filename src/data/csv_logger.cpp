// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#if defined(EDITH_CSV_LOG)
#include "data/csv_logger.h"
#include "data/gauge_bus.h"
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>

// CYD 2.8" (ESP32-2432S028R) microSD card pins on VSPI (separate from TFT HSPI)
static constexpr int SD_PIN_SCK  = 18;
static constexpr int SD_PIN_MISO = 19;
static constexpr int SD_PIN_MOSI = 23;
static constexpr int SD_PIN_CS   = 5;

static SPIClass sSdSpi(VSPI);
static File sFile;
static bool sSdOk = false;
static char sFileName[24] = "";
static uint32_t sRows = 0;
static uint32_t sLastTickMs = 0;
static uint32_t sLastFlushMs = 0;

namespace csv_logger {

void begin() {
    sSdSpi.begin(SD_PIN_SCK, SD_PIN_MISO, SD_PIN_MOSI, SD_PIN_CS);
    if (!SD.begin(SD_PIN_CS, sSdSpi, 4000000)) {
        Serial.println("[csv] SD card not detected — USB CSV streaming active");
        sSdOk = false;
        return;
    }

    for (int i = 1; i <= 999; i++) {
        snprintf(sFileName, sizeof(sFileName), "/log_%03d.csv", i);
        if (!SD.exists(sFileName)) break;
    }
    sFile = SD.open(sFileName, FILE_WRITE);
    if (sFile) {
        sFile.println("time_ms,rpm,tps_pct,maf_gps,lambda,o2_v,afr,ect_c,speed_kmh");
        sFile.flush();
        sSdOk = true;
        Serial.printf("[csv] SD logging -> %s\n", sFileName);
    } else {
        Serial.println("[csv] SD open failed — USB CSV streaming active");
        sSdOk = false;
    }
}

static inline void fmtOpt(char *out, size_t cap, bool ok, float v, int dec) {
    if (!ok) { out[0] = '\0'; return; }
    snprintf(out, cap, "%.*f", dec, v);
}

void tick(uint32_t nowMs) {
    if (nowMs - sLastTickMs < 250u) return; // 4 Hz
    sLastTickMs = nowMs;

    GaugeSnapshot snap;
    bus::snapshot(snap);
    if (snap.link != Link::Live && snap.link != Link::Simulated) return;

    const bool hasRpm = channelFresh(snap, CH_RPM, nowMs);
    const bool hasTps = channelFresh(snap, CH_THROTTLE, nowMs);
    const bool hasMaf = channelFresh(snap, CH_MAF, nowMs);
    const bool hasLam = channelFresh(snap, CH_LAMBDA1, nowMs);
    const bool hasO2  = channelFresh(snap, CH_O2_V1, nowMs);
    const bool hasAfr = channelFresh(snap, CH_AFR, nowMs);
    const bool hasEct = channelFresh(snap, CH_COOLANT, nowMs);
    const bool hasSpd = channelFresh(snap, CH_SPEED, nowMs);

    if (!hasRpm && !hasTps && !hasMaf && !hasLam && !hasO2) return;

    char bRpm[16], bTps[16], bMaf[16], bLam[16], bO2[16], bAfr[16], bEct[16], bSpd[16];
    fmtOpt(bRpm, sizeof(bRpm), hasRpm, snap.value[CH_RPM], 0);
    fmtOpt(bTps, sizeof(bTps), hasTps, snap.value[CH_THROTTLE], 1);
    fmtOpt(bMaf, sizeof(bMaf), hasMaf, snap.value[CH_MAF], 2);
    fmtOpt(bLam, sizeof(bLam), hasLam, snap.value[CH_LAMBDA1], 3);
    fmtOpt(bO2,  sizeof(bO2),  hasO2,  snap.value[CH_O2_V1], 3);
    fmtOpt(bAfr, sizeof(bAfr), hasAfr, snap.value[CH_AFR], 2);
    fmtOpt(bEct, sizeof(bEct), hasEct, snap.value[CH_COOLANT], 1);
    fmtOpt(bSpd, sizeof(bSpd), hasSpd, snap.value[CH_SPEED], 1);

    char row[144];
    snprintf(row, sizeof(row), "%lu,%s,%s,%s,%s,%s,%s,%s,%s",
             (unsigned long)nowMs, bRpm, bTps, bMaf, bLam, bO2, bAfr, bEct, bSpd);

    Serial.printf("CSVLOG,%s\n", row);

    if (sSdOk && sFile) {
        sFile.println(row);
        sRows++;
        if ((nowMs - sLastFlushMs) >= 2000u || (sRows % 8u) == 0u) {
            sFile.flush();
            sLastFlushMs = nowMs;
        }
    }
}

bool sdReady() { return sSdOk; }
const char *sdFile() { return sFileName; }
uint32_t rowCount() { return sRows; }

} // namespace csv_logger

#endif // EDITH_CSV_LOG
