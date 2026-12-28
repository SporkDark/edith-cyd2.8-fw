// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Mockup v3 UI port: the five pages of F:/CYD/mockup/index.html, drawn with the
// firmware's own RGB565 canvas so the panel shows the same design.
//
// The render path stays pure: main.cpp hands over one MkView (the values the bus
// currently holds), and this class turns it into pixels. Nothing here reads the
// bus or the panel — that keeps the layout testable on the host.
#include <stdint.h>
#include "data/anomaly_ai.h"
#include "data/gauge_bus.h"
#include "data/service_tracker.h"
#include "ui/canvas.h"
#include "ui/mockup_theme.h"

// The parameters the mockup can show on a card or in a cell (P[] in the mockup).
enum MkParam : uint8_t {
    MKP_SPEED = 0, MKP_RPM, MKP_COOL, MKP_IAT, MKP_OIL, MKP_AMB, MKP_BATT,
    MKP_THR, MKP_LOAD, MKP_MAP, MKP_BOOST, MKP_MAF, MKP_TIMING, MKP_FUEL, MKP_AFR,
    MKP_GEAR,
    MKP_HV_SOC, MKP_HV_KW, MKP_HV_DV, MKP_DPF_SOOT, MKP_DPF_P, MKP_DPF_TMP,
    MKP_CACT, MKP_ATF, MKP_FUEL_LVL, MKP_RANGE,
    MKP_COUNT
};

// One frame of vehicle state, already gathered by main.cpp.
struct MkView {
    bool     stale = false;      // the OBD link is not live
    bool     has[MKP_COUNT] = {}; // per-value presence
    float    val[MKP_COUNT] = {};
    float    rawSpeedKmh = 0.0f; // unsmoothed speed for drag timer
    float    rawVolt = 0.0f;     // unsmoothed battery voltage for crank detection
    int      rpm = 0;
    int      speed = 0;
    int      gear = -1;          // -2 = R, -1 = unknown, 0 = neutral, 1..7
    char     linkMsg[16] = {};
    bool     dtcs = false;       // at least one stored DTC
    int      dtcCount = 0;
    uint32_t runMs = 0;          // engine runtime
    HvBatteryState hv = {};      // Hybrid / EV HV Battery Monitor snapshot
    DpfState       dpf = {};     // Diesel DPF Monitor snapshot
    bool     hasFuelLph = false;
    float    fuelLph = 0.0f;       // smoothed fuel consumption, L/h
    bool     fuelIsIdleLph = false;// true when speed < 3 km/h -> show L/h instead of km/L
};

// Pages, in the mockup's order.
#if defined(EDITH_MOTO_BUILD)
enum MkPage : uint8_t { MK_PAGE_DASH = 0, MK_PAGE_DATA, MK_PAGE_DRAG, MK_PAGE_DIAG, MK_PAGE_SETUP, MK_PAGE_MOCHI, MK_PAGE_COUNT };
#else
enum MkPage : uint8_t { MK_PAGE_DASH = 0, MK_PAGE_DATA, MK_PAGE_GRAPH, MK_PAGE_DRAG, MK_PAGE_DIAG, MK_PAGE_SETUP, MK_PAGE_MOCHI, MK_PAGE_COUNT };
#endif

// Drag timer state machine
enum DragState : uint8_t { DRAG_WAIT_STOP = 0, DRAG_ARMED, DRAG_RUNNING, DRAG_DONE };

// Sub-pages (the mockup's S.sub).
enum MkSub : uint8_t { MK_SUB_NONE = 0, MK_SUB_FOCUS, MK_SUB_GEARCAL, MK_SUB_THEMECUST, MK_SUB_SERVICE, MK_SUB_TRIP, MK_SUB_HV, MK_SUB_DPF, MK_SUB_WARMUP, MK_SUB_PORTAL, MK_SUB_SHIFTPICK };

// Shift light bar styles
enum MkShiftStyle : uint8_t { MK_SHIFT_SEG = 0, MK_SHIFT_DOT, MK_SHIFT_CTR, MK_SHIFT_SWEEP, MK_SHIFT_CHASE, MK_SHIFT_COUNT };

// Gear indicator style (the mockup's S.gearUI).
enum MkGearUi : uint8_t { MK_GEAR_OFF = 0, MK_GEAR_BOX, MK_GEAR_STRIP };

class MockupUI {
public:
    void begin();                          // load NVS-backed settings
    void setScreenSize(int w, int h) { uiW_ = w; uiH_ = h; }
    uint8_t driveUi() const { return driveUi_; }
    void setDriveUi(uint8_t d);
    int  uiW() const { return uiW_; }
    int  uiH() const { return uiH_; }
    bool is480() const { return uiW_ == 480 && uiH_ == 320; }
    void draw(Canvas &cv, const MkView &v, uint32_t nowMs);
    bool handleTouch(int x, int y, const MkView &v, uint32_t nowMs);
    bool handleDrag(int x, int y, bool isStart, bool isEnd);
    bool dragging() const { return dragSlider_ >= 0; }
    bool canSwipe() const { return bootDone_ && pick_ < 0 && sub_ == MK_SUB_NONE && dragSlider_ < 0; }
    bool swiping() const { return swipeActive_ || swipeAnim_; }
    void beginSwipeDrag(int dxPx);
    void updateSwipeDrag(int dxPx);
    void endSwipeDrag(int dxPx, float velPxPerSec, uint32_t nowMs);
    bool aiAlert() const { return aiAlert_; }
    void setAiAlert(bool on);
    void setAutoClrP0420(bool on);
    // Touch while the picker overlay is open consumes the tap; the caller must not
    // also treat it as a swipe.
    bool overlayOpen() const { return pick_ >= 0; }

    // ---- state the rest of the app needs ----
    uint8_t page() const { return page_; }
    uint8_t sub() const { return sub_; }
    uint8_t themeIdx() const { return theme_; }
    void setThemeIdx(uint8_t t);
    void setCustomColors(uint32_t bg, uint32_t panel, uint32_t border, uint32_t acc,
                         uint32_t txt, uint32_t warn, uint32_t bad, bool save = false) {
        customTheme_.name = "CUSTOM";
        customTheme_.bg = bg;
        customTheme_.panel = panel;
        customTheme_.frame = panel;
        customTheme_.frameLine = border;
        customTheme_.line = border;
        customTheme_.acc = acc;
        customTheme_.seg = acc;
        customTheme_.txt = txt;
        customTheme_.warn = warn;
        customTheme_.bad = bad;
        theme_ = MK_THEME_COUNT;
        if (save) saveCustomTheme();
    }
    void setCustomExtra(uint32_t lab, uint32_t seg, uint32_t segMid, uint32_t track, uint32_t shiftFill) {
        customTheme_.name = "CUSTOM";
        customTheme_.lab = lab;
        customTheme_.seg = seg;
        customTheme_.segMid = segMid;
        customTheme_.track = track;
        customTheme_.shiftFill = shiftFill;
        theme_ = MK_THEME_COUNT;
    }
    void setCustomTiles(const uint32_t bgs[5], bool clearLines = true) {
        customTheme_.name = "CUSTOM";
        for (int i = 0; i < 5; i++) {
            customTheme_.cardBgs[i] = bgs[i];
            if (clearLines) customTheme_.cardLines[i] = 0;
        }
        customTheme_.cardBgs[5] = bgs[0];
        if (clearLines) customTheme_.cardLines[5] = 0;
        theme_ = MK_THEME_COUNT;
    }
    void commitCustomTheme() { saveCustomTheme(); }
    void setHasCustomLogo(bool on) { hasCustomLogo_ = on; }
    const MkTheme &currentTheme() const { return T(); }
    uint8_t autoLight() const { return autoLight_; } // 0=OFF, 1=AUTO:BL, 2=AUTO:DAY
    bool autoBright() const { return autoLight_ > 0; }
    bool autoDay() const { return autoLight_ == 2; }
    void setAutoLight(uint8_t mode);
    void setAutoDay(bool on) { setAutoLight(on ? 2 : 0); }
    void setLiveBacklight(int pct) { liveBl_ = (pct < 5) ? 5 : (pct > 100 ? 100 : pct); }
    bool idlePet() const { return idlePet_; }
    void setIdlePet(bool on);
    bool flipScreen() const { return flip180_; }
    void setFlip180(bool flip);
    int  ambientPct() const { return ambient_; }
    void setAmbient(int pct);
    bool unitsMph() const { return mph_; }
    void setUnitsMph(bool mph);
    bool tempFahr() const { return fahr_; }
    void setTempFahr(bool fahr);
    bool boostPsi() const { return boostPsi_; }
    void setBoostPsi(bool psi);
    bool econL100() const { return econL100_; }
    void setEconL100(bool l100);
    uint8_t gearUi() const { return gearUi_; }
    void setGearUi(uint8_t g);
    int  shiftRpm() const { return shiftRpm_; }
    void setShiftRpm(int r);
    int  rpmScale() const { return rpmScale_; }
    void setRpmScale(int r);
    int  alertTemp() const { return alertTemp_; }
    void setAlertTemp(int c);
    int  lowVolt() const { return lowVolt_; }
    void setLowVolt(float v);
    int  brightness() const { return brightness_; }
    void setBrightness(int pct);
    int  tankLiters() const { return tankL_; }
    void cycleTankLiters();
    float avgKmlForRange() const;
    // The number of gear slots the calibration uses (5 or 6).
    int  gearCount() const { return gears_; }
    void setGearCount(int n);
    bool learning() const { return learn_; }
    uint8_t shiftStyle() const { return shiftStyle_; }
    void setShiftStyle(uint8_t s);
    bool simMode() const { return simMode_; }
    void setSimMode(bool on);
    void setAutoSim(bool on) { autoSim_ = on; }
    bool autoSim() const { return autoSim_; }
    bool consumeUserSimToggle() { bool r = userSimToggle_; userSimToggle_ = false; return r; }
    void setBtReady(bool on) { btReady_ = on; }
    bool inDragMode() const { return page_ == MK_PAGE_DRAG; }
    bool inHvMode() const { return sub_ == MK_SUB_HV; }
    uint8_t hvProfile() const { return hvProfile_; }
    bool inDpfMode() const { return sub_ == MK_SUB_DPF; }
    uint8_t dpfProfile() const { return dpfProfile_; }
    bool wantsBgHv() const;
    bool wantsBgDpf() const;
    bool wantsBgAtf() const;
    uint8_t dragPollLevel() const {
        if (page_ != MK_PAGE_DRAG) return 0;
        return (dragState_ == DRAG_ARMED || dragState_ == DRAG_RUNNING) ? 2 : 1;
    }
    void resetSession();
    void showToast(const char *msg, uint32_t nowMs) { toast(msg, nowMs); }
    bool consumeDtcScan() { bool r = dtcScanReq_; dtcScanReq_ = false; return r; }
    bool consumeDtcClear() { bool r = dtcClearReq_; dtcClearReq_ = false; return r; }
    void setDtcList(const char codes[][8], int count);
    void enterPortalMode() { bootDone_ = true; sub_ = MK_SUB_PORTAL; page_ = MK_PAGE_SETUP; }
    void setPortalClients(int n) { portalClients_ = n; }
    bool consumePortalEnter() { bool r = portalEnterReq_; portalEnterReq_ = false; return r; }
    bool consumePortalReboot() { bool r = portalRebootReq_; portalRebootReq_ = false; return r; }
    bool consumeTouchCal() { bool r = touchCalReq_; touchCalReq_ = false; return r; }
    // The gear ratios the panel has learned (or the defaults), for the host test.
    const float *gearRatios() const { return ratios_; }

private:
    struct Hist { float rpm, spd, thr; };
    static constexpr int HIST_N = 64;

    uint8_t page_ = MK_PAGE_DASH;
    uint8_t sub_ = MK_SUB_NONE;
    uint8_t hvProfile_ = HV_PROF_AUTO;
    uint8_t dpfProfile_ = DPF_PROF_AUTO;
    uint8_t setupTab_ = 0;
    uint8_t custTab_ = 0;
    int8_t  dragSlider_ = -1;
    bool    aiAlert_ = true;
    bool    autoClrP0420_ = false;    // NVS "ac0420": auto-clear P0420 only when stopped
    bool    p0420ClearedTrip_ = false;
    bool    p0420AutoCleared_ = false;
    bool    lastStopped_ = false;
    uint32_t lastAutoScanMs_ = 0;
    uint32_t stoppedSinceMs_ = 0;
    AnomalyAI ai_;
    uint8_t theme_ = MK_THEME_TILES;
    uint8_t shiftStyle_ = MK_SHIFT_SEG;
    uint8_t gearUi_ = MK_GEAR_BOX;
    bool simMode_ = false;
    bool autoSim_ = false;
    bool userSimToggle_ = false;
    bool btReady_ = false;
    bool dtcScanReq_ = false;
    bool dtcClearReq_ = false;
    bool dtcConfirm_ = false;
    char dtcCodes_[6][8] = {};
    int  dtcListCount_ = 0;
    MkTheme customTheme_ = {};
    uint8_t autoLight_ = 0;           // 0=OFF, 1=AUTO:BL, 2=AUTO:DAY
    bool    dayActive_ = false;       // hysteresis latch for DAY theme
    int     liveBl_ = 100;            // live smoothed backlight % for SETUP display
    bool mph_ = false;
    bool fahr_ = false;
    bool boostPsi_ = false;
    bool econL100_ = false;
    bool warmGuard_ = true;
    int  warmTargetC_ = 75;
    int  coldRevRpm_ = 3500;
    bool warmSeenCold_ = false;
    bool warmNotified_ = false;
    int  ambient_ = 20;
    int  brightness_ = 100;
    int  shiftRpm_ = 6500;
    int  rpmScale_ = 6000;            // 5000 (Diesel), 6000, or 8000
    int  alertTemp_ = 110;
    float lowVolt_ = 12.0f;
    int  gears_ = 6;                  // 5, 6, or 7 speeds
    int  focus_ = MKP_RPM;

    uint8_t cards_[6] = { MKP_SPEED, MKP_COOL, MKP_IAT, MKP_BATT, MKP_THR, MKP_BOOST };
    uint8_t driveUi_ = 1;             // 0 = Dual-Ring, 1 = Classic, 2 = 80s JDM, 3 = Apex Half-Arc, 4 = R34 MFD, 5 = Pixel Arcade, 6 = MFD Arc, 7 = GT-7 Amber, 8 = GT-7 Ice, 9 = Classic V2 (6-card)
    uint8_t dataPage_ = 0;            // 0 = STD PIDs, 1 = HV / DPF PIDs
    uint8_t pickPage_ = 0;            // 0 = STD picker tab, 1 = HV / DPF picker tab
    int     pick_ = -1;               // -1 = no overlay
    uint32_t ackUntil_ = 0;           // warning acknowledged until (ms)
    uint32_t toastUntil_ = 0;
    char    toast_[32] = {};
    uint32_t pageT_ = 0;              // ms since the page changed (fade)
    uint32_t bootMs_ = 0;             // the boot screen's own clock
    uint32_t lastHist_ = 0;
    bool    bootDone_ = false;
    bool    fuelIdleLph_ = false;
    int     tankL_ = 43;
    float   longAvgKml_ = 12.0f;
    uint32_t lastAvgSaveMs_ = 0;

    // Gear calibration
    float   ratios_[7] = { 7.0f, 12.4f, 18.2f, 24.4f, 30.6f, 36.8f, 43.0f };
    uint8_t learned_[7] = {};
    bool    learn_ = false;
    bool    autoGear_ = true;         // AI online ratio clustering
    uint32_t gearLastSampleMs_ = 0;
    int     gearPrevSpd_ = 0;
    int     gearPrevRpm_ = 0;
    int     learnFound_ = 0;
    float   learnCluster_[7] = {};
    int     learnCount_[7] = {};
    uint32_t learnStart_ = 0;

    Hist    hist_[HIST_N] = {};
    int     histLen_ = 0;
    float   maxSpeed_ = 0;
    float   peakRpm_ = 0;
    uint32_t peakAt_ = 0;

    // Saved crank & 0-100 Drag Timer state
    float      savedCrankVolt_ = 0.0f;
    DragState  dragState_ = DRAG_WAIT_STOP;
    uint32_t   dragStopSinceMs_ = 0;
    uint32_t   dragStartMs_ = 0;
    uint32_t   dragT60Ms_ = 0;
    uint32_t   dragT100Ms_ = 0;
    uint32_t   dragBest100Ms_ = 0;
    uint32_t   savedBest100Ms_ = 0;
    float      dragLastSpd_ = 0.0f;
    uint32_t   dragLastMs_ = 0;
    float      dragPeakSpd_ = 0.0f;
    uint32_t   dragAbortStopMs_ = 0;
    uint32_t   dragClearTapMs_ = 0;

    // 1:1 Horizontal swipe & cubic ease-out state
    bool       swipeActive_ = false;
    bool       swipeAnim_ = false;
    float      swipeX_ = 0.0f;
    float      swipeFrom_ = 0.0f;
    float      swipeTo_ = 0.0f;
    uint32_t   swipeStartMs_ = 0;
    uint32_t   swipeDurMs_ = 180;
    uint8_t    swipeOtherPage_ = 0;
    uint8_t    swipeTargetPage_ = 0;

    // User-configurable Service Reminder tracker
    ServiceTracker svc_;
    int8_t         svcSel_ = -1;       // -1 = 4-item list, 0..3 = detail editor
    uint32_t       svcResetTapMs_ = 0;

    // Mochi Buddy + Idle Auto-Switch state
    struct MochiPart {
        float x = 0, y = 0, vx = 0, vy = 0, life = 0, maxLife = 1;
        uint8_t kind = 0; // 0 = heart, 1 = 'Z'
    };
    bool     idlePet_ = false;        // NVS "idlepet": auto-switch to Mochi when stopped
    bool     flip180_ = false;        // NVS "flip180": rotate screen & touch 180 deg (left USB)
    bool     portalUrlQr_ = false;
    int      portalClients_ = 0;
    bool     portalEnterReq_ = false;
    bool     portalRebootReq_ = false;
    bool     touchCalReq_ = false;
    bool     hasCustomLogo_ = false;
    int      pressX_ = 0, pressY_ = 0;
    uint32_t pressUntilMs_ = 0;
    uint8_t  pendingSub_ = MK_SUB_NONE;
    uint32_t pendingSubAtMs_ = 0;
    bool     autoMochiActive_ = false;// true only when entered via auto idle-switch
    uint32_t idleStopSinceMs_ = 0;
    uint32_t lastUserNavMs_ = 0;
    uint32_t mochiPetUntil_ = 0;
    uint32_t mochiLastMs_ = 0;
    uint32_t mochiNextBlinkMs_ = 0;
    uint32_t mochiNextZMs_ = 0;
    float    mochiBlinkAmt_ = 0.0f;
    uint8_t  mochiBlinkPhase_ = 0;    // 0 idle, 1 closing, 2 opening
    bool     mochiDoubleBlink_ = false;
    float    mochiLookX_ = 0.0f;
    float    mochiLookY_ = 0.0f;
    float    mochiTargetX_ = 0.0f;
    float    mochiTargetY_ = 0.0f;
    uint32_t mochiTouchLookUntil_ = 0;
    MochiPart mochiParts_[6] = {};

    // ---- helpers ----
    int      uiW_ = 320;
    int      uiH_ = 240;
    int      sx(int x) const { return is480() ? (x * 3) / 2 : x; }
    int      sy(int y) const { return is480() ? (y * 4) / 3 : y; }
    const MkTheme &T() const;
    uint16_t c(uint32_t rgb) const { return rgb565(rgb); }
    float    paramValue(const MkView &v, int p) const;
    uint8_t  paramDec(int p) const;
    uint32_t paramColor(const MkView &v, int p, float val) const;
    const char *paramName(int p) const;
    const char *paramUnit(int p) const;
    const char *paramPid(int p) const;
    void   toast(const char *msg, uint32_t nowMs);
    void   drawFooter(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawRpmBar(Canvas &cv, const MkView &v);
    void   drawGearInd(Canvas &cv, const MkView &v, uint32_t nowMs, int yOverride = -1);
    void   drawCard(Canvas &cv, const MkView &v, int x, int y, int w, int h, int idx, bool big);
    void   drawDash(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveRing(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveJdm80s(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveApex(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveR34(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveMfdArc(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveGt7(Canvas &cv, const MkView &v, uint32_t nowMs, bool ice);
    void   drawDrivePixel(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDriveClassicV2(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawData(Canvas &cv, const MkView &v);
    void   drawFocus(Canvas &cv, const MkView &v);
    void   drawGraph(Canvas &cv, const MkView &v);
    void   updateDrag(const MkView &v, uint32_t nowMs);
    void   resetDrag();
    void   drawDrag(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDiag(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawHvBattery(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawDpfMonitor(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawTripInsights(Canvas &cv, uint32_t nowMs);
    void   drawService(Canvas &cv, uint32_t nowMs);
    void   drawWarmup(Canvas &cv);
    void   drawPortal(Canvas &cv, uint32_t nowMs);
    void   drawSetup(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawSetupSlider(Canvas &cv, int y, float pct, const char *disp, bool active) const;
    void   updateMochi(const MkView &v, uint32_t nowMs);
    void   drawMochi(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   spawnMochiHearts(int cx, int cy);
    void   drawGearCal(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawThemeCust(Canvas &cv, uint32_t nowMs);
    void   drawShiftPick(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawShiftPreview(Canvas &cv, uint8_t style, int x, int y, int w, int h, int R);
    void   drawPicker(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   saveCustomTheme();
    void   drawAlert(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   drawBoot(Canvas &cv, const MkView &v, uint32_t nowMs);
    void   pushHistory(const MkView &v, uint32_t nowMs);
    void   gearLearnStep(const MkView &v, uint32_t nowMs);
    float  stableRatio(const MkView &v, uint32_t nowMs) const;
    void   setGear(int idx, const MkView &v, uint32_t nowMs);
    void   stepTheme(int delta);
    void   animateToPage(uint8_t targetPage, int dir, uint32_t nowMs);
    void   finishSwipeIfNeeded();
    void   drawPage(Canvas &cv, uint8_t pg, const MkView &v, uint32_t nowMs);
};
