// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
// E.D.I.T.H. Race Dash — CYD 2.8" (ILI9341 320x240 + XPT2046 + ELM327 BT)
#include <Arduino.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <nvs_flash.h>
#include <Preferences.h>
#include <math.h>
#include <string.h>

#include "config.h"
#include "data/gauge_bus.h"
#include "data/log_tee.h"
#include "data/obd_source.h"
#include "data/sim_source.h"
#if defined(EDITH_MOTO_BUILD)
#include "data/kline_source.h"
#endif
#include "hw/aux_io.h"
#include "net/wifi_portal.h"
#if defined(EDITH_CSV_LOG)
#include "data/csv_logger.h"
#endif
#if defined(TOUCH_CST816)
#include "hw/cst816_touch.h"
#else
#include "hw/xpt2046_touch.h"
#endif
#include "ui/canvas.h"
#include "ui/mockup_theme.h"
#include "ui/mockup_ui.h"

#ifndef BACKLIGHT_PWM
#define BACKLIGHT_PWM 1
#endif
#ifndef HAS_LDR
#define HAS_LDR 1
#endif

static TFT_eSPI tft;
#if defined(TOUCH_CST816)
static Cst816Touch touch(TOUCH_SDA, TOUCH_SCL, TOUCH_INT, TOUCH_ADDR);
#else
static Xpt2046Touch touch(TOUCH_CS, TOUCH_CLK, TOUCH_DIN, TOUCH_DOUT);
#endif
static ObdSource obdSource;
static SimSource simSource;
#if defined(EDITH_MOTO_BUILD)
static KlineSource klineSource;
#endif
static MockupUI ui;

#if defined(BOARD_NICEMCU28)
alignas(4) static uint16_t sStripBuf[2][320 * 15];
static Canvas sCanvas(sStripBuf[0], 320 * 15);
static bool sUseDma = false;

static inline void swapStripBytes(uint16_t *buf, int count) {
    uint32_t *p = (uint32_t *)buf;
    int n = count >> 1;
    for (int i = 0; i < n; i++) {
        uint32_t v = p[i];
        p[i] = ((v & 0x00FF00FFu) << 8) | ((v & 0xFF00FF00u) >> 8);
    }
}
#elif defined(BOARD_CYD35)
static uint16_t sStripBuf[480 * 20];
static Canvas sCanvas(sStripBuf, 480 * 20);
#else
static uint16_t sStripBuf[320 * 30];
static Canvas sCanvas(sStripBuf, 320 * 30);
#endif

enum GestureMode : uint8_t { GM_NONE = 0, GM_UNDECIDED, GM_SLIDER, GM_SWIPE };

struct TouchTrack {
    bool        down = false;
    int         downX = 0, downY = 0;
    int         lastX = 0, lastY = 0;
    uint32_t    downMs = 0;
    uint32_t    lastSampleMs = 0;
    float       velX = 0.0f;
    GestureMode mode = GM_NONE;
    bool        latched = false;
    int         latDownX = 0, latDownY = 0, latLastX = 0, latLastY = 0;
    uint32_t    latDownMs = 0, latUpMs = 0;
    float       latVelX = 0.0f;
    GestureMode latMode = GM_NONE;
};
static TouchTrack sTouch;
static bool sCurFlip = false;
static bool sPortalMode = false;

static void sampleTouch(uint32_t nowMs) {
    if (touch.Pressed()) {
        int tx = (int)touch.X();
        int ty = (int)touch.Y();
        if (sCurFlip) {
            tx = 319 - tx;
            ty = 239 - ty;
        }
        if (!sTouch.down) {
            sTouch.down = true;
            sTouch.downX = sTouch.lastX = tx;
            sTouch.downY = sTouch.lastY = ty;
            sTouch.downMs = sTouch.lastSampleMs = nowMs;
            sTouch.velX = 0.0f;
            sTouch.mode = GM_NONE;
        } else {
            uint32_t dt = (nowMs > sTouch.lastSampleMs) ? (nowMs - sTouch.lastSampleMs) : 0;
            if (dt >= 6) {
                float inst = (float)(tx - sTouch.lastX) * 1000.0f / (float)dt;
                if (tx != sTouch.lastX || dt >= 25) {
                    sTouch.velX = 0.65f * inst + 0.35f * sTouch.velX;
                }
                sTouch.lastX = tx;
                sTouch.lastY = ty;
                sTouch.lastSampleMs = nowMs;
            }
        }
    } else if (sTouch.down) {
        sTouch.down = false;
        if (!sTouch.latched) {
            sTouch.latched = true;
            sTouch.latDownX = sTouch.downX;
            sTouch.latDownY = sTouch.downY;
            sTouch.latLastX = sTouch.lastX;
            sTouch.latLastY = sTouch.lastY;
            sTouch.latDownMs = sTouch.downMs;
            sTouch.latUpMs = nowMs;
            sTouch.latVelX = sTouch.velX;
            sTouch.latMode = sTouch.mode;
        }
        sTouch.mode = GM_NONE;
    }
}

static portMUX_TYPE sMailMux = portMUX_INITIALIZER_UNLOCKED;
struct DtcMailbox {
    bool scanDone = false;
    bool clearDone = false;
    bool clearOk = false;
    bool notLinked = false;
    int  count = 0;
    char codes[6][8] = {};
};
static DtcMailbox sDtcMail;

static volatile int8_t sSerialSrcCmd = 0; // +1 = manual SIM, -1 = OBD BT
static volatile bool sPauseObd = false;
static volatile bool sObdConnected = false;
static volatile bool sObdLive = false;
static volatile bool sDtcScanReq = false;
static volatile bool sDtcClearReq = false;
static bool sPwmAttached = false;
static int  sLastBright = -1;
static int  sLastDuty = -1;
static bool sLdrStream = false;
static int  sLdrRaw = 0;
static int  sAmbPct = 0;
static int  sAutoBlCur = -1;

static uint32_t pctToGammaDuty(int pct) {
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    float norm = (float)pct / 100.0f;
    uint32_t duty = (uint32_t)lroundf(255.0f * powf(norm, 2.2f));
    if (duty < 6) duty = 6;
    if (duty > 255) duty = 255;
    return duty;
}

static void applyBacklight(int pct) {
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
#if BACKLIGHT_PWM
    if (!ObdSource::btUp) return;
    uint32_t duty = pctToGammaDuty(pct);
    if (!sPwmAttached) {
        ledcAttach(TFT_BL, 5000, 8);
        sPwmAttached = true;
        ledcWrite(TFT_BL, duty);
        delay(3);
        ledcWrite(TFT_BL, duty);
        sLastBright = pct;
        sLastDuty = (int)duty;
        return;
    }
    if (pct != sLastBright || (int)duty != sLastDuty) {
        sLastBright = pct;
        sLastDuty = (int)duty;
        if (!ledcWrite(TFT_BL, duty)) {
            ledcAttach(TFT_BL, 5000, 8);
            ledcWrite(TFT_BL, duty);
        }
    }
#else
    (void)pct;
    digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);
#endif
}

static bool sSimStarted = false;

static void dataTask(void *arg) {
    (void)arg;
#if defined(EDITH_MOTO_BUILD)
    vTaskDelay(pdMS_TO_TICKS(800));
    klineSource.setProfile(KLINE_PROF_HONDA_4P);
    klineSource.begin();
    ObdSource::btUp = true; // bypass BT wait banner on moto wired K-Line build
    for (;;) {
        if (sPauseObd) {
            vTaskDelay(pdMS_TO_TICKS(100));
        } else {
            klineSource.poll();
            sObdConnected = klineSource.live();
            sObdLive = klineSource.live();
            vTaskDelay(sObdLive ? 2 : pdMS_TO_TICKS(10));
        }
    }
#else
    // Start Bluedroid at 1.5s (while splash is still running) before Dual-Ring LUT allocates
    vTaskDelay(pdMS_TO_TICKS(1500));
    Serial.printf("[mem] pre-bt free=%u maxBlk=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    obdSource.begin();
    ObdSource::setScanBudget(4000);
    bool loggedBt = false;

    for (;;) {
        if (!loggedBt && ObdSource::btUp) {
            loggedBt = true;
            Serial.printf("[mem] post-bt free=%u maxBlk=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
        }
        if (sDtcScanReq) {
            sDtcScanReq = false;
            if (obdSource.live()) {
                char codes[6][8] = {};
                int n = obdSource.readDTC(codes, 6);
                portENTER_CRITICAL(&sMailMux);
                sDtcMail.scanDone = true;
                sDtcMail.count = n;
                memcpy(sDtcMail.codes, codes, sizeof codes);
                portEXIT_CRITICAL(&sMailMux);
            } else {
                portENTER_CRITICAL(&sMailMux);
                sDtcMail.notLinked = true;
                portEXIT_CRITICAL(&sMailMux);
            }
        }
        if (sDtcClearReq) {
            sDtcClearReq = false;
            if (obdSource.live()) {
                bool ok = obdSource.clearDTC();
                portENTER_CRITICAL(&sMailMux);
                sDtcMail.clearDone = true;
                sDtcMail.clearOk = ok;
                portEXIT_CRITICAL(&sMailMux);
            } else {
                portENTER_CRITICAL(&sMailMux);
                sDtcMail.notLinked = true;
                portEXIT_CRITICAL(&sMailMux);
            }
        }

        if (sPauseObd) {
            sObdConnected = obdSource.connected();
            sObdLive = obdSource.live();
            vTaskDelay(pdMS_TO_TICKS(100));
        } else {
            obdSource.poll();
            sObdConnected = obdSource.connected();
            sObdLive = obdSource.live();
            vTaskDelay(sObdLive ? 1 : pdMS_TO_TICKS(10));
        }
    }
#endif
}

#if !defined(TOUCH_CST816)
static bool sCalReq = false;

static void loadTouchCal() {
    Preferences p;
    int xmin = TOUCH_CAL_X_MIN, xmax = TOUCH_CAL_X_MAX;
    int ymin = TOUCH_CAL_Y_MIN, ymax = TOUCH_CAL_Y_MAX;
    bool axis = true;
    if (p.begin("tcal", true)) {
        if (p.isKey("xmin")) {
            xmin = p.getInt("xmin", xmin);
            xmax = p.getInt("xmax", xmax);
            ymin = p.getInt("ymin", ymin);
            ymax = p.getInt("ymax", ymax);
            axis = p.getBool("axis", true);
        }
        p.end();
    }
#if defined(BOARD_CYD35)
    touch.setCal(xmin, xmax, ymin, ymax, 480, 320, axis);
#else
    touch.setCal(xmin, xmax, ymin, ymax, 320, 240, axis);
#endif
}

static void runTouchCalWizard() {
    tft.setRotation(1);
#if defined(BOARD_CYD35)
    static const int kPts[4][2] = { {20, 20}, {460, 20}, {460, 300}, {20, 300} };
#else
    static const int kPts[4][2] = { {20, 20}, {300, 20}, {300, 220}, {20, 220} };
#endif
    uint16_t rawX[4] = {}, rawY[4] = {};
    // Wait for release first so held press doesn't trigger corner 0
    while (touch.Pressed()) delay(20);

    for (int i = 0; i < 4; i++) {
        tft.fillScreen(TFT_BLACK);
        tft.setTextColor(TFT_CYAN, TFT_BLACK);
        tft.drawCentreString("TOUCH CALIBRATION", 160, 88, 2);
        tft.setTextColor(TFT_WHITE, TFT_BLACK);
        char msg[32];
        snprintf(msg, sizeof msg, "TAP CROSSHAIR %d/4", i + 1);
        tft.drawCentreString(msg, 160, 112, 2);
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
        tft.drawCentreString("WAIT 10s TO CANCEL", 160, 140, 1);

        int cx = kPts[i][0], cy = kPts[i][1];
        tft.drawCircle(cx, cy, 10, TFT_YELLOW);
        tft.drawFastHLine(cx - 14, cy, 29, TFT_RED);
        tft.drawFastVLine(cx, cy - 14, 29, TFT_RED);

        uint32_t t0 = millis();
        bool got = false;
        while (millis() - t0 < CAL_TIMEOUT_MS) {
            uint16_t z1 = 0, rx = 0, ry = 0;
            touch.probe(z1, rx, ry);
            if (z1 >= TOUCH_Z_MIN && rx > 40 && rx < 4055 && ry > 40 && ry < 4055) {
                delay(35);
                touch.probe(z1, rx, ry);
                if (z1 >= TOUCH_Z_MIN && rx > 40 && rx < 4055 && ry > 40 && ry < 4055) {
                    rawX[i] = rx;
                    rawY[i] = ry;
                    got = true;
                    tft.fillCircle(cx, cy, 6, TFT_GREEN);
                    while (touch.Pressed()) delay(20);
                    delay(180);
                    break;
                }
            }
            delay(15);
        }
        if (!got) {
            tft.fillScreen(TFT_BLACK);
            tft.setTextColor(TFT_ORANGE, TFT_BLACK);
            tft.drawCentreString("CAL CANCELLED", 160, 112, 2);
            delay(500);
            return;
        }
    }

    // Auto-detect axis swap from horizontal vs vertical span of raw channel 0
    int dx0 = abs(((int)rawX[1] + (int)rawX[2]) / 2 - ((int)rawX[0] + (int)rawX[3]) / 2);
    int dy0 = abs(((int)rawX[2] + (int)rawX[3]) / 2 - ((int)rawX[0] + (int)rawX[1]) / 2);
    bool axis = (dx0 >= dy0);
    auto getX = [&](int idx) { return axis ? (int)rawX[idx] : (int)rawY[idx]; };
    auto getY = [&](int idx) { return axis ? (int)rawY[idx] : (int)rawX[idx]; };

    int xL = (getX(0) + getX(3)) / 2, xR = (getX(1) + getX(2)) / 2;
    int yT = (getY(0) + getY(1)) / 2, yB = (getY(2) + getY(3)) / 2;
#if defined(BOARD_CYD35)
    int xmin = xL - (xR - xL) * 20 / 440;
    int xmax = xR + (xR - xL) * 20 / 440;
    int ymin = yT - (yB - yT) * 20 / 280;
    int ymax = yB + (yB - yT) * 20 / 280;

    touch.setCal(xmin, xmax, ymin, ymax, 480, 320, axis);
#else
    int xmin = xL - (xR - xL) * 20 / 280;
    int xmax = xR + (xR - xL) * 20 / 280;
    int ymin = yT - (yB - yT) * 20 / 200;
    int ymax = yB + (yB - yT) * 20 / 200;

    touch.setCal(xmin, xmax, ymin, ymax, 320, 240, axis);
#endif
    Preferences p;
    if (p.begin("tcal", false)) {
        p.putInt("xmin", xmin);
        p.putInt("xmax", xmax);
        p.putInt("ymin", ymin);
        p.putInt("ymax", ymax);
        p.putBool("axis", axis);
        p.end();
    }
    Serial.printf("[tcal] saved xmin=%d xmax=%d ymin=%d ymax=%d axis=%d\n",
                  xmin, xmax, ymin, ymax, axis ? 1 : 0);

    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.drawCentreString("TOUCH CAL SAVED!", 160, 110, 2);
    delay(650);
    tft.setRotation(sCurFlip ? 3 : 1);
}
#endif // !TOUCH_CST816

static void handleSerialCmds() {
    static char line[64];
    static size_t pos = 0;
    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r') continue;
        if (c == '\n') {
            line[pos] = 0;
            pos = 0;
            if (strcmp(line, "sim=on") == 0) sSerialSrcCmd = 1;
            else if (strcmp(line, "sim=off") == 0) sSerialSrcCmd = -1;
#if !defined(TOUCH_CST816)
            else if (strcmp(line, "cal") == 0) { sCalReq = true; }
#endif
            else if (strncmp(line, "obd=", 4) == 0) ObdSource::command(line + 4);
            else if (strncmp(line, "at=", 3) == 0) ObdSource::sendAt(line + 3);
#if HAS_LDR
            else if (strcmp(line, "ldr") == 0) {
                Serial.printf("[ldr] raw=%d inst=%d amb=%d%% bl=%d%% duty=%d mode=%u\n",
                              sLdrRaw, analogRead(LDR_PIN), sAmbPct, sLastBright, sLastDuty, ui.autoLight());
            } else if (strcmp(line, "ldr=on") == 0) {
                sLdrStream = true;
                Serial.println("[ldr] stream=on");
            } else if (strcmp(line, "ldr=off") == 0) {
                sLdrStream = false;
                Serial.println("[ldr] stream=off");
            } else if (strncmp(line, "auto=", 5) == 0) {
                int m = atoi(line + 5);
                if (m < 0) m = 0;
                if (m > 2) m = 2;
                ui.setAutoLight((uint8_t)m);
                Serial.printf("[ldr] mode=%u\n", ui.autoLight());
            }
#endif
        } else if (pos + 1 < sizeof line) {
            line[pos++] = c;
        }
    }
}

static int estimateGear(int spd, int rpm, const float *ratios, int gears) {
    if (spd < 3) return 0; // Neutral
    if (rpm < 500) return -1;
    float r = (float)spd / (float)rpm * 1000.0f;
    int best = -1;
    float bestErr = 1.0f;
    for (int i = 0; i < gears; i++) {
        if (ratios[i] <= 0.1f) continue;
        float e = fabsf(r - ratios[i]) / ratios[i];
        if (e < bestErr) { bestErr = e; best = i + 1; }
    }
    return (bestErr < 0.10f) ? best : -1;
}

static void buildView(const GaugeSnapshot &s, MkView &v, uint32_t nowMs) {
    memset(&v, 0, sizeof v);
    v.gear = -1;
    strlcpy(v.linkMsg, s.linkMsg, sizeof v.linkMsg);
    v.stale = (s.link != Link::Live && s.link != Link::Simulated);
    v.runMs = nowMs;

    auto grab = [&](Channel ch, int mkp) {
        if (channelFresh(s, ch, nowMs)) {
            v.has[mkp] = true;
            v.val[mkp] = s.value[ch];
        }
    };
    grab(CH_SPEED,       MKP_SPEED);
    grab(CH_RPM,         MKP_RPM);
    grab(CH_COOLANT,     MKP_COOL);
    grab(CH_IAT,         MKP_IAT);
    grab(CH_OIL,         MKP_OIL);
    grab(CH_AMBIENT,     MKP_AMB);
    grab(CH_VOLTAGE,     MKP_BATT);
    grab(CH_THROTTLE,    MKP_THR);
    grab(CH_ENGINE_LOAD, MKP_LOAD);
    grab(CH_MAP,         MKP_MAP);
    grab(CH_MAF,         MKP_MAF);
    grab(CH_TIMING,      MKP_TIMING);
    grab(CH_AFR,         MKP_AFR);
    grab(CH_CACT,        MKP_CACT);
    grab(CH_ATF,         MKP_ATF);

    v.rawSpeedKmh = v.has[MKP_SPEED] ? v.val[MKP_SPEED] : 0.0f;
    v.rawVolt     = v.has[MKP_BATT]  ? v.val[MKP_BATT]  : 0.0f;

    if (v.has[MKP_MAP]) {
        float baro = channelFresh(s, CH_BARO, nowMs) ? s.value[CH_BARO] : 101.325f;
        v.has[MKP_BOOST] = true;
        v.val[MKP_BOOST] = (v.val[MKP_MAP] - baro) / 100.0f;
    }

    int rawRpm   = v.has[MKP_RPM]   ? (int)lroundf(v.val[MKP_RPM])   : 0;
    int rawSpeed = v.has[MKP_SPEED] ? (int)lroundf(v.val[MKP_SPEED]) : 0;
    if (channelFresh(s, CH_GEAR, nowMs)) {
        v.gear = (int)lroundf(s.value[CH_GEAR]);
    } else if (!v.stale) {
        v.gear = estimateGear(rawSpeed, rawRpm, ui.gearRatios(), ui.gearCount());
    }
    if (v.gear == -2 || v.gear >= 0) {
        v.has[MKP_GEAR] = true;
        v.val[MKP_GEAR] = (float)v.gear;
    }

    // Time-based smoothing on fast-moving live OBD channels so numbers glide smoothly at ~30 FPS
    static uint32_t s_lastSmoothMs = 0;
    static float    s_smVal[MKP_COUNT] = {};
    static bool     s_smInit[MKP_COUNT] = {};
    if (s.link == Link::Live && !v.stale) {
        float dt = (s_lastSmoothMs && nowMs > s_lastSmoothMs) ? (float)(nowMs - s_lastSmoothMs) / 1000.0f : 0.033f;
        if (dt > 0.25f) dt = 0.25f;
        float alpha = 1.0f - expf(-dt / 0.10f); // 100 ms time constant
        static const int kSmoothIds[] = { MKP_SPEED, MKP_RPM, MKP_THR, MKP_LOAD, MKP_MAP, MKP_BOOST, MKP_MAF, MKP_TIMING };
        for (int id : kSmoothIds) {
            if (!v.has[id]) { s_smInit[id] = false; continue; }
            if (!s_smInit[id]) { s_smVal[id] = v.val[id]; s_smInit[id] = true; }
            else {
                s_smVal[id] += (v.val[id] - s_smVal[id]) * alpha;
                if (fabsf(v.val[id] - s_smVal[id]) < 0.05f) s_smVal[id] = v.val[id];
            }
            v.val[id] = s_smVal[id];
        }
    } else {
        memset(s_smInit, 0, sizeof s_smInit);
    }
    s_lastSmoothMs = nowMs;

    v.rpm   = v.has[MKP_RPM]   ? (int)lroundf(v.val[MKP_RPM])   : 0;
    v.speed = v.has[MKP_SPEED] ? (int)lroundf(v.val[MKP_SPEED]) : 0;

    // 3-tier Fuel Economy (Tier 1: 015E Fuel Rate, Tier 2: 0110 MAF, Tier 3: MAP+RPM+IAT)
    static uint32_t s_lastFuelMs = 0;
    static float    s_smLph = 0.0f;
    static bool     s_smLphInit = false;
    bool  hasLph = false;
    float rawLph = 0.0f;
    if (!v.stale) {
        if (channelFresh(s, CH_FUEL_RATE, nowMs) && s.value[CH_FUEL_RATE] > 0.05f && s.value[CH_FUEL_RATE] < 120.0f) {
            rawLph = s.value[CH_FUEL_RATE];
            hasLph = true;
        } else if (v.has[MKP_MAF] && v.val[MKP_MAF] >= 0.2f) {
            if (ui.rpmScale() == 5000) {
                float load = v.has[MKP_LOAD] ? v.val[MKP_LOAD] : 35.0f;
                if (load < 0.0f) load = 0.0f;
                if (load > 100.0f) load = 100.0f;
                float afrD = 38.0f - 0.20f * load;
                rawLph = (v.val[MKP_MAF] / (afrD * 835.0f)) * 3600.0f;
            } else {
                rawLph = (v.val[MKP_MAF] / (14.7f * 745.0f)) * 3600.0f;
                float trimPct = (channelFresh(s, CH_STFT1, nowMs) ? s.value[CH_STFT1] : 0.0f)
                              + (channelFresh(s, CH_LTFT1, nowMs) ? s.value[CH_LTFT1] : 0.0f);
                float trimMul = 1.0f + trimPct * 0.01f;
                if (trimMul < 0.75f) trimMul = 0.75f;
                if (trimMul > 1.25f) trimMul = 1.25f;
                rawLph *= trimMul;
            }
            if (v.rawSpeedKmh >= 15.0f && rawRpm >= 1300 &&
                v.has[MKP_THR] && v.val[MKP_THR] < 16.0f &&
                v.has[MKP_LOAD] && v.val[MKP_LOAD] < 16.0f) {
                rawLph *= 0.15f; // DFCO coasting attenuation
            }
            hasLph = (rawLph > 0.05f);
        } else if (v.has[MKP_MAP] && rawRpm > 200) {
            float iatK = (v.has[MKP_IAT] ? v.val[MKP_IAT] : 30.0f) + 273.15f;
            float imap = (float)rawRpm * v.val[MKP_MAP] / iatK * 0.5f;
            float mafEst = (imap / 60.0f) * 0.80f * 1.5f * (28.97f / 8.314f);
            rawLph = (mafEst / (14.7f * 745.0f)) * 3600.0f;
            hasLph = (rawLph > 0.05f);
        }
    }
    if (!v.stale && hasLph) {
        float dtF = (s_lastFuelMs && nowMs > s_lastFuelMs) ? (float)(nowMs - s_lastFuelMs) / 1000.0f : 0.10f;
        if (dtF > 0.5f) dtF = 0.5f;
        if (!s_smLphInit) { s_smLph = rawLph; s_smLphInit = true; }
        else {
            float aF = 1.0f - expf(-dtF / 2.0f);
            s_smLph += (rawLph - s_smLph) * aF;
        }
        v.hasFuelLph = true;
        v.fuelLph = s_smLph;
        if (s_smLph > 0.05f) {
            if (v.rawSpeedKmh >= 3.0f) {
                float kml = v.rawSpeedKmh / s_smLph;
                if (kml > 99.9f) kml = 99.9f;
                v.has[MKP_FUEL] = true;
                v.val[MKP_FUEL] = kml;
                v.fuelIsIdleLph = false;
            } else {
                v.has[MKP_FUEL] = true;
                v.val[MKP_FUEL] = s_smLph;
                v.fuelIsIdleLph = true;
            }
        }
    } else {
        s_smLphInit = false;
        s_smLph = 0.0f;
    }
    s_lastFuelMs = nowMs;

    // 012F Fuel Tank Level (%) smoothed over 45s + estimated Range (km)
    static uint32_t s_lastTankMs = 0;
    static float    s_smTankPct = 0.0f;
    static bool     s_smTankInit = false;
    if (!v.stale && channelFresh(s, CH_FUEL_LEVEL, nowMs)) {
        float rawTank = s.value[CH_FUEL_LEVEL];
        if (rawTank < 0.0f) rawTank = 0.0f;
        if (rawTank > 100.0f) rawTank = 100.0f;
        float dtT = (s_lastTankMs && nowMs > s_lastTankMs) ? (float)(nowMs - s_lastTankMs) / 1000.0f : 0.1f;
        if (dtT > 2.0f) dtT = 2.0f;
        if (!s_smTankInit) { s_smTankPct = rawTank; s_smTankInit = true; }
        else {
            float aT = 1.0f - expf(-dtT / 45.0f);
            s_smTankPct += (rawTank - s_smTankPct) * aT;
        }
        v.has[MKP_FUEL_LVL] = true;
        v.val[MKP_FUEL_LVL] = s_smTankPct;
        float remL = (s_smTankPct / 100.0f) * (float)ui.tankLiters();
        float rangeKm = remL * ui.avgKmlForRange();
        if (rangeKm < 0.0f) rangeKm = 0.0f;
        if (rangeKm > 1500.0f) rangeKm = 1500.0f;
        v.has[MKP_RANGE] = true;
        v.val[MKP_RANGE] = rangeKm;
    } else if (v.stale) {
        s_smTankInit = false;
    }
    s_lastTankMs = nowMs;

    bus::hvSnapshot(v.hv);
    bus::dpfSnapshot(v.dpf);
    if (v.hv.hasSoc)    { v.has[MKP_HV_SOC]   = true; v.val[MKP_HV_SOC]   = v.hv.soc; }
    if (v.hv.hasPack)   { v.has[MKP_HV_KW]    = true; v.val[MKP_HV_KW]    = v.hv.packKw; }
    if (v.hv.hasBlocks) { v.has[MKP_HV_DV]    = true; v.val[MKP_HV_DV]    = v.hv.deltaV; }
    if (v.dpf.hasSoot)  { v.has[MKP_DPF_SOOT] = true; v.val[MKP_DPF_SOOT] = v.dpf.sootG; }
    if (v.dpf.hasDiffP) { v.has[MKP_DPF_P]    = true; v.val[MKP_DPF_P]    = v.dpf.diffMbar; }
    if (v.dpf.hasTemp)  { v.has[MKP_DPF_TMP]  = true; v.val[MKP_DPF_TMP]  = v.dpf.tempC; }
}

void setup() {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, !TFT_BACKLIGHT_ON);

    Serial.begin(115200);
    static const char kEdithOrigin[] __attribute__((used)) =
        "E.D.I.T.H. Race Dash (c) 2026 E.D.I.T.H. Lab | https://github.com/SporkDark/edith-cyd2.8-fw | https://edith-dash.edithlab.workers.dev/";
    Serial.println(kEdithOrigin);
#if HAS_LDR
    aux_hw::beginLdr();
    sLdrRaw = aux_hw::readLdrRaw();
    Serial.printf("[ldr] init raw=%d\n", sLdrRaw);
#endif
#if !defined(BOARD_NICEMCU28)
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);
#endif
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
#ifdef SHARED_RESET_PIN
    pinMode(SHARED_RESET_PIN, OUTPUT);
    digitalWrite(SHARED_RESET_PIN, LOW);
    delay(20);
    digitalWrite(SHARED_RESET_PIN, HIGH);
    delay(50);
#endif
    tft.begin();
    tft.setRotation(1);
    tft.setSwapBytes(true);
    tft.fillScreen(TFT_BLACK);
#if defined(BOARD_NICEMCU28)
    sUseDma = tft.initDMA();
    Serial.printf("[tft] DMA=%d free=%u maxBlk=%u\n", sUseDma ? 1 : 0, ESP.getFreeHeap(), ESP.getMaxAllocHeap());
#endif

    pinMode(0, INPUT_PULLUP); // onboard BOOT button -> hold 1.2s for Touch Cal
    touch.begin();
#if !defined(TOUCH_CST816)
    loadTouchCal();
#endif

#if defined(BOARD_CYD35)
    ui.setScreenSize(480, 320);
#endif
    ui.begin();
#if defined(EDITH_MOTO_SIM)
    ui.setSimMode(true);
    ui.setAutoSim(false);
    sPauseObd = true;
    sObdLive = true;
#endif
    sCurFlip = ui.flipScreen();
    tft.setRotation(sCurFlip ? 3 : 1);
    digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);

    {
        Preferences p;
        if (p.begin("mkui", false)) {
            sPortalMode = p.getBool("portal_boot", false);
            if (sPortalMode) p.putBool("portal_boot", false);
            p.end();
        }
    }
    if (sPortalMode) {
        wifi_portal::begin();
        ui.enterPortalMode();
    } else {
        xTaskCreatePinnedToCore(dataTask, "obd_task", 12288, nullptr, 1, nullptr, 0);
    }
#if defined(EDITH_CSV_LOG)
    csv_logger::begin();
#endif
}

void loop() {
    uint32_t nowMs = millis();
    handleSerialCmds();
#if defined(EDITH_CSV_LOG)
    csv_logger::tick(nowMs);
#endif

    if (sPortalMode) {
        wifi_portal::poll();
        ui.setPortalClients(wifi_portal::clientCount());
        if (wifi_portal::consumeBeepReq()) {
            aux_hw::triggerTestBeep(nowMs);
        }
        aux_hw::tick(nowMs, BUZZER_MODE_ALERT, 0, 9000, false, false);
        if (ui.consumePortalReboot() || wifi_portal::rebootRequested()) {
            wifi_portal::end();
            delay(150);
            ESP.restart();
        }
    } else if (ui.consumePortalEnter()) {
        Preferences p;
        if (p.begin("mkui", false)) { p.putBool("portal_boot", true); p.end(); }
        delay(120);
        ESP.restart();
    }

#if !defined(TOUCH_CST816)
    // Hold onboard BOOT button (GPIO 0) >= 1.2s to enter 4-corner Touch Calibration
    static uint32_t bootBtnMs = 0;
    if (digitalRead(0) == LOW) {
        if (bootBtnMs == 0) bootBtnMs = nowMs;
        else if (nowMs - bootBtnMs >= 1200) { bootBtnMs = 0; sCalReq = true; }
    } else {
        bootBtnMs = 0;
    }
    if (ui.consumeTouchCal()) sCalReq = true;
    if (sCalReq) {
        sCalReq = false;
        runTouchCalWizard();
        return;
    }
#endif

#if HAS_LDR
    sLdrRaw = aux_hw::readLdrRaw();
    sAmbPct = (int)(ldrPerceivedLight(sLdrRaw) * 100.0f + 0.5f);
    ui.setAmbient(sAmbPct);
    if (ui.autoBright()) {
        int targetBl = ldrMapAutoBrightness(sLdrRaw, AUTO_BRIGHT_MIN_DEF, AUTO_BRIGHT_MAX_DEF);
        static uint32_t sLastBlStepMs = 0;
        if (sAutoBlCur < 0) {
            sAutoBlCur = targetBl;
            sLastBlStepMs = nowMs;
        } else if (nowMs - sLastBlStepMs >= 40) {
            sLastBlStepMs = nowMs;
            int diff = targetBl - sAutoBlCur;
            if (diff > 3) diff = 3;
            else if (diff < -3) diff = -3;
            sAutoBlCur += diff;
        }
        ui.setLiveBacklight(sAutoBlCur);
        applyBacklight(sAutoBlCur);
    } else {
        sAutoBlCur = ui.brightness();
        ui.setLiveBacklight(sAutoBlCur);
        applyBacklight(sAutoBlCur);
    }
    if (sLdrStream) {
        static uint32_t sLastLdrLogMs = 0;
        if (nowMs - sLastLdrLogMs >= 300) {
            sLastLdrLogMs = nowMs;
            Serial.printf("[ldr] raw=%d inst=%d amb=%d%% bl=%d%% duty=%d mode=%u\n",
                          sLdrRaw, analogRead(LDR_PIN), sAmbPct, sLastBright, sLastDuty, ui.autoLight());
        }
    }
#else
    ui.setAmbient(0);
    applyBacklight(ui.brightness());
#endif

    GaugeSnapshot snap;
    bus::snapshot(snap);
    MkView view;
    buildView(snap, view, nowMs);

    // Touch handling (mid-frame 125 Hz sampled drag sliders + 1:1 swipe + tap)
    sampleTouch(nowMs);
    if (sTouch.latched) {
        sTouch.latched = false;
        int dx = sTouch.latLastX - sTouch.latDownX;
        int dy = sTouch.latLastY - sTouch.latDownY;
        if (sTouch.latMode == GM_SLIDER) {
            ui.handleDrag(sTouch.latLastX, sTouch.latLastY, false, true);
        } else if (sTouch.latMode == GM_SWIPE) {
            if (abs(dx) < 28 && abs(dy) < 28 && (sTouch.latUpMs - sTouch.latDownMs) < 350) {
                ui.endSwipeDrag(0, 0.0f, nowMs);
                ui.handleTouch(sTouch.latDownX, sTouch.latDownY, view, nowMs);
            } else {
                ui.endSwipeDrag(dx, sTouch.latVelX, nowMs);
            }
        } else if (sTouch.latMode == GM_NONE && ui.handleDrag(sTouch.latDownX, sTouch.latDownY, true, false)) {
            ui.handleDrag(sTouch.latLastX, sTouch.latLastY, false, true);
        } else if (ui.canSwipe() && sTouch.latDownY < 213 && abs(dx) >= 28 && abs(dx) > abs(dy)) {
            ui.beginSwipeDrag(dx);
            ui.endSwipeDrag(dx, sTouch.latVelX, nowMs);
        } else {
            ui.handleTouch(sTouch.latDownX, sTouch.latDownY, view, nowMs);
        }
    }
    if (sTouch.down) {
        if (sTouch.mode == GM_NONE) {
            if (ui.handleDrag(sTouch.downX, sTouch.downY, true, false)) {
                sTouch.mode = GM_SLIDER;
            } else {
                sTouch.mode = GM_UNDECIDED;
            }
        }
        if (sTouch.mode == GM_SLIDER) {
            ui.handleDrag(sTouch.lastX, sTouch.lastY, false, false);
        } else if (sTouch.mode == GM_UNDECIDED) {
            int dx = sTouch.lastX - sTouch.downX;
            int dy = sTouch.lastY - sTouch.downY;
            if (ui.canSwipe() && sTouch.downY < 213 && abs(dx) >= 22 && abs(dx) * 4 > abs(dy) * 5) {
                sTouch.mode = GM_SWIPE;
                ui.beginSwipeDrag(dx);
            }
        } else if (sTouch.mode == GM_SWIPE) {
            ui.updateSwipeDrag(sTouch.lastX - sTouch.downX);
        }
    }

    if (ui.consumeDtcScan()) sDtcScanReq = true;
    if (ui.consumeDtcClear()) sDtcClearReq = true;

    // Drain Core 0 DTC result mailbox safely on Core 1
    DtcMailbox mail;
    bool hasMail = false;
    portENTER_CRITICAL(&sMailMux);
    if (sDtcMail.scanDone || sDtcMail.clearDone || sDtcMail.notLinked) {
        mail = sDtcMail;
        memset(&sDtcMail, 0, sizeof sDtcMail);
        hasMail = true;
    }
    portEXIT_CRITICAL(&sMailMux);
    if (hasMail) {
        if (mail.notLinked) {
            ui.showToast("OBD NOT LINKED", nowMs);
        }
        if (mail.scanDone) {
            ui.setDtcList(mail.codes, mail.count);
            if (mail.count > 0) {
                char tb[24];
                snprintf(tb, sizeof tb, "FOUND %d DTC", mail.count);
                ui.showToast(tb, nowMs);
#if !defined(BOARD_NICEMCU28)
                if (ui.aiAlert()) aux_hw::triggerTestBeep(nowMs);
#endif
            } else {
                ui.showToast("NO DTC FOUND", nowMs);
            }
        }
        if (mail.clearDone) {
            if (mail.clearOk) {
                char empty[1][8] = {};
                ui.setDtcList(empty, 0);
                ui.showToast("DTC CLEARED", nowMs);
            } else {
                ui.showToast("CLEAR FAILED", nowMs);
            }
        }
    }

    // Core 1 single-owner source state machine: OBD <-> Auto-SIM (bg hunt) <-> Manual-SIM
    enum SrcMode : uint8_t { SRC_OBD = 0, SRC_AUTO_SIM, SRC_MANUAL_SIM };
#if defined(EDITH_MOTO_SIM)
    static SrcMode  sSrcMode = SRC_MANUAL_SIM;
#else
    static SrcMode  sSrcMode = SRC_OBD;
#endif
    static bool     sAutoSimAllowed = false;
    static uint32_t sObdHuntStartMs = 0;

    if (ObdSource::btUp && sObdHuntStartMs == 0) sObdHuntStartMs = nowMs;
    if (sObdLive) sAutoSimAllowed = false;

    bool wantManualSwitch = false;
    bool targetSim = false;
    int8_t serCmd = sSerialSrcCmd;
    if (serCmd != 0) {
        sSerialSrcCmd = 0;
        wantManualSwitch = true;
        targetSim = (serCmd > 0);
        ui.consumeUserSimToggle();
    } else if (ui.consumeUserSimToggle()) {
        wantManualSwitch = true;
        targetSim = ui.simMode();
    }

    if (wantManualSwitch) {
        sAutoSimAllowed = false;
        sSrcMode = targetSim ? SRC_MANUAL_SIM : SRC_OBD;
        ui.setAutoSim(false);
        ui.setSimMode(targetSim);
        sPauseObd = (sSrcMode == SRC_MANUAL_SIM);
        ObdSource::bgHunt = false;
        if (!targetSim && sSimStarted) { simSource.end(); sSimStarted = false; }
        bus::clear();
        if (!targetSim) bus::setLink(Link::Connecting, "OBD BT");
        ui.resetSession();
        if (serCmd != 0) ui.showToast(targetSim ? "SIM MODE: ON" : "OBD BT MODE", nowMs);
    } else if (sSrcMode == SRC_OBD && sAutoSimAllowed && ObdSource::btUp && !sObdConnected &&
               sObdHuntStartMs > 0 && (nowMs - sObdHuntStartMs >= 30000)) {
        sSrcMode = SRC_AUTO_SIM;
        sPauseObd = false;
        ObdSource::bgHunt = true;
        bus::clear();
        ui.resetSession();
        ui.setAutoSim(true);
        ui.setSimMode(true);
        ui.showToast("AUTO SIM - HUNTING OBD", nowMs);
        Serial.println("[src] entered AUTO_SIM (background OBD hunt active)");
    } else if (sSrcMode == SRC_AUTO_SIM && sObdConnected) {
        sSrcMode = SRC_OBD;
        ObdSource::bgHunt = false;
        if (sSimStarted) { simSource.end(); sSimStarted = false; }
        bus::clear();
        bus::setLink(Link::Connecting, "ELM LINK");
        ui.resetSession();
        ui.setAutoSim(false);
        ui.setSimMode(false);
        ui.showToast("OBD FOUND! LINKING...", nowMs);
        Serial.println("[src] real OBD connected -> switching from AUTO_SIM to OBD");
    }

    const bool inSim = (sSrcMode != SRC_OBD);
    ObdSource::fastSpeed = ui.dragPollLevel();
    ObdSource::hvMode = ui.inHvMode();
    ObdSource::hvProfile = ui.hvProfile();
    ObdSource::dpfMode = ui.inDpfMode();
    ObdSource::dpfProfile = ui.dpfProfile();
    ObdSource::hvBg = ui.wantsBgHv();
    ObdSource::dpfBg = ui.wantsBgDpf();
    ObdSource::atfBg = ui.wantsBgAtf();
    ui.setBtReady(ObdSource::btUp || inSim);


#if !defined(BOARD_NICEMCU28)
    // Live audio alerts on CYD 2.8" onboard speaker amp (GPIO26 / JST "SPEAK")
    if (!sPortalMode) {
        static uint8_t sPrevDtcCount = 0;
        if (!view.stale && view.dtcCount > 0 && sPrevDtcCount == 0 && ui.aiAlert()) {
            aux_hw::triggerTestBeep(nowMs);
        }
        sPrevDtcCount = view.stale ? 0 : view.dtcCount;
        bool coolWarn = !view.stale && view.has[MKP_COOL] && view.val[MKP_COOL] >= (float)(ui.alertTemp() - 8);
        bool coolCrit = !view.stale && view.has[MKP_COOL] && view.val[MKP_COOL] >= (float)ui.alertTemp();
        bool voltCrit = !view.stale && view.has[MKP_BATT] && view.val[MKP_BATT] < 11.5f && view.rpm >= 450;
        aux_hw::tick(nowMs, ui.aiAlert() ? BUZZER_MODE_ALERT : BUZZER_MODE_OFF,
                     view.rpm, ui.shiftRpm(), coolWarn, coolCrit || voltCrit);
    }
#endif

    // Run SimSource in loop() when SIM (Auto or Manual) is active
    if (inSim) {
        if (!sSimStarted) { simSource.begin(); sSimStarted = true; }
        simSource.setScale(ui.rpmScale());
        simSource.poll();
        bus::setLink(Link::Simulated, (sSrcMode == SRC_AUTO_SIM) ? "AUTO SIM" : "SIM");
        nowMs = millis();
        bus::snapshot(snap);
        buildView(snap, view, nowMs);
        view.stale = false;
    } else if (sSimStarted) {
        simSource.end();
        sSimStarted = false;
        bus::clear();
        bus::setLink(Link::Connecting, "OBD BT");
    }

    // Compose and push strips (16x15 on NiceMCU DMA, 8x30 on classic CYD)
    if (ui.flipScreen() != sCurFlip) {
        sCurFlip = ui.flipScreen();
        tft.setRotation(sCurFlip ? 3 : 1);
    }
    uint16_t bg565 = rgb565(ui.currentTheme().bg);
#if defined(BOARD_NICEMCU28)
    if (sUseDma) {
        tft.startWrite();
        for (int strip = 0; strip < 16; strip++) {
            int y = strip * 15;
            uint16_t *cur = sStripBuf[strip & 1];
            sCanvas.px = cur;
            sCanvas.begin(0, y, 320, 15, bg565);
            ui.draw(sCanvas, view, nowMs);

            swapStripBytes(cur, 320 * 15);
            if (strip == 4 || strip == 9 || strip == 13) sampleTouch(millis());
            tft.pushImageDMA(0, y, 320, 15, (const uint16_t *)cur);
        }
        tft.dmaWait();
        tft.endWrite();
    } else {
        sCanvas.px = sStripBuf[0];
        for (int strip = 0; strip < 16; strip++) {
            int y = strip * 15;
            sCanvas.begin(0, y, 320, 15, bg565);
            ui.draw(sCanvas, view, nowMs);

            if (strip == 4 || strip == 9 || strip == 13) sampleTouch(millis());
            tft.pushImage(0, y, 320, 15, sStripBuf[0]);
        }
    }
#elif defined(BOARD_CYD35)
    for (int strip = 0; strip < 16; strip++) {
        int y = strip * 20;
        sCanvas.begin(0, y, 480, 20, bg565);
        ui.draw(sCanvas, view, nowMs);
        if (strip == 4 || strip == 9 || strip == 13) sampleTouch(millis());
        tft.pushImage(0, y, 480, 20, sStripBuf);
    }
#else
    for (int strip = 0; strip < 8; strip++) {
        int y = strip * 30;
        sCanvas.begin(0, y, 320, 30, bg565);
        ui.draw(sCanvas, view, nowMs);

        if (strip == 2 || strip == 5) sampleTouch(millis());
        tft.pushImage(0, y, 320, 30, sStripBuf);
    }
#endif

    if (ui.swiping() || ui.dragging()) yield();
    else delay(nowMs < 3200 ? 1 : 2);
}
