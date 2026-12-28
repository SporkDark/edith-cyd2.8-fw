// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// OBD-II via an ELM327 Bluetooth Classic adapter (the common blue "OBDII" dongles).
//
// Runs as a simple blocking state machine inside the data task:
//   BT start -> pair/connect -> ELM init (ATZ, ATE0 …) -> find ECU (0100) -> poll PIDs
// RPM is polled on every other request so the shift bar stays responsive (~5-10 Hz on
// a typical CAN car); the gaps carry the fast-moving values (speed, MAP, pedal, timing)
// and, once every 7th, a slow one (temperatures, trims, fuel rate).
// Any failure drops back a step and retries; the status bar shows where it is.
#include "data/source.h"
#include "data/gauge_bus.h"
#include "data/obd_parse.h"
#include <stddef.h>
#include <stdint.h>

class ObdSource : public DataSource {
public:
    const char *name() const override { return "OBD BT"; }
    void begin() override;
    void end() override;
    void poll() override;

    // Serial command tail after "obd=": "scan"/"forget", "list", "AA:BB:CC:DD:EE:FF",
    // "pin=0000". Remembered adapters live in NVS kna0..kna3; safe to call from another
    // core. Returns false if not understood.
    static bool command(const char *arg);

    // Queue one raw ELM327 command (at=ATP22) for the data task; returns false if too long.
    static bool sendAt(const char *cmd);

    // Drag timer cadence: 0=normal, 1=drag idle/done (33% speed), 2=drag ARMED/RUNNING burst (67% speed).
    static volatile uint8_t fastSpeed;

    // True during background Auto-SIM OBD hunting: silences transient Connecting/Error link status.
    static volatile bool bgHunt;

    // Universal Hybrid / EV HV Battery Monitor mode (activated while viewing HV BATT page)
    static volatile bool hvMode;
    static volatile uint8_t hvProfile;

    // Universal Diesel DPF Monitor mode (activated while viewing DPF MONITOR page)
    static volatile bool dpfMode;
    static volatile uint8_t dpfProfile;

    // Background slow-slot polling when HV or DPF cards are placed on DASH or DATA p2
    static volatile bool hvBg;
    static volatile bool dpfBg;
    static volatile bool atfBg;

    // Inquiry budget for the BT scan. Boot uses the full 10 s; the background hunt that
    // auto-SIM keeps running wants a short burst, otherwise the panel freezes for 10 s
    // every time it looks for the adapter.
    static void setScanBudget(uint32_t ms);

    // True only when the SPP link to the adapter is actually open (btUp just means the
    // radio came up). auto-SIM uses this to hand the gauges back to OBD.
    bool connected() const;
    bool live() const { return btStarted_ && state_ == S_RUN; }
    VehicleBrand brand() const { return brand_; }
    const char *vin() const { return vin_; }

    // True once the Bluetooth controller has finished starting. Starting it resets
    // the LEDC peripheral, so anything PWM-driven (the backlight) must attach after.
    static volatile bool btUp;

    // True while the controller is actually resident. Measured on this board: it holds
    // ~80 KB, and WiFi cannot start alongside it — esp_wifi_start returns ESP_ERR_NO_MEM
    // and the half-started wifi task then trips the watchdog and reboots the panel.
    // Anything that wants the other radio has to wait for this to go false.
    static bool radioUp();

    // DTC (Diagnostic Trouble Codes) — Mode 03/04
    // readDTC(): returns number of codes found, fills dtcCodes[] with "P0123" strings.
    // clearDTC(): returns true if ECU acknowledged (44 reply).
    // These block the data task — call only when not polling PIDs.
    int  readDTC(char dtcCodes[][8], int maxCodes);
    bool clearDTC();

private:
    enum State : uint8_t { S_BT_START, S_CONNECT, S_INIT, S_SEARCH, S_RUN, S_WAIT };
    static uint32_t s_scanMs;        // current inquiry budget, see setScanBudget()
    State    state_ = S_BT_START;
    State    after_ = S_CONNECT;     // state to resume after S_WAIT
    uint32_t waitUntil_ = 0;
    bool     btStarted_ = false;
    uint8_t  errors_ = 0;
    uint8_t  noData_[32] = {};       // per-PID "NO DATA" counter, >=3 = unsupported
    uint8_t  hotSlot_ = 0;           // position in kHot
    uint8_t  restSlot_ = 0;          // position in kRest
    uint16_t tick_ = 0;              // request counter; drives the RPM / hot / rest cadence
    bool     voltFromEcu_ = false;   // 0142 answered: prefer it over the adapter's ATRV
    char     resp_[512];             // sized for multi-frame Mode 09/21/22 hybrid/EV/UDS replies
    VehicleBrand brand_ = BRAND_UNKNOWN;
    char     vin_[18] = {};
    bool     hvHeaderDirty_ = false;
    uint8_t  hvCurHeader_ = 0;
    uint8_t  hvLastProf_ = 0;
    uint8_t  hvAutoIdx_ = HV_PROF_TOY_G3;
    uint8_t  hvAutoFail_ = 0;
    uint8_t  hvStep_ = 0;
    bool     hvCycleOk_ = false;
    HvBatteryState hvState_ = {};
    uint8_t  dpfCurHeader_ = 0;
    uint8_t  dpfLastProf_ = 0;
    uint8_t  dpfAutoIdx_ = DPF_PROF_RENAULT;
    uint8_t  dpfAutoFail_ = 0;
    uint8_t  dpfStep_ = 0;
    bool     dpfCycleOk_ = false;
    DpfState dpfState_ = {};
    uint32_t lastBgHvMs_ = 0;
    uint32_t lastBgDpfMs_ = 0;
    uint32_t lastBgAtfMs_ = 0;
    int8_t   atfLocked_ = -1;
    uint8_t  atfProbe_ = 0;
    uint32_t lastBgOilMs_ = 0;
    int8_t   oil22Locked_ = -1;     // -1=probe, 0=221310, 1=22F45C, 2=22202F(VAG), 3=222007(REN), -2=retired
    uint8_t  oil22Fails_ = 0;
    uint32_t lastBmwGearMs_ = 0;
    int8_t   bmwGearState_ = 0;     // 0=probe, 1=active, -1=retired
    uint8_t  bmwGearFails_ = 0;
    bool     isKline_ = false;       // true when active protocol is ISO 9141-2 / KWP2000 (3/4/5)
#if defined(EDITH_SX4_BETA)
    bool     sx4Can2100_ = false;    // true when locked to Suzuki SX4 CAN 2100 stream
    uint8_t  sx4Fails_ = 0;
#endif
    // What the last elm() actually saw: a slow clone answers after our window closes, and the
    // only way to tell "late" from "never" is to print the byte count and the elapsed time.
    // The black ELM327 clone died at ATE0 with the echo only and no prompt at all.
    uint32_t lastReplyMs_ = 0;
    uint16_t lastBytes_ = 0;
    char     mac_[18] = {};          // adapter to connect to ("" = scan)
    char     pin_[17] = {};           // fixed PIN ("" = cycle the common ones)
    uint8_t  pinIdx_ = 0;
    uint8_t  macFails_ = 0;
    uint8_t  nodataRun_ = 0;         // consecutive NO DATA replies
    uint8_t  searchFails_ = 0;       // consecutive S_SEARCH failures with BT still up -> force reconnect
    uint32_t pidMask_[5] = {};       // supported PIDs 01-A0 (0100, 0120 … 0180), [0] = 0: unknown
    float    lastRpm_ = -1.0f;
    uint32_t lastRpmMs_ = 0;
    uint8_t  crankTick_ = 0;
    // A support mask fetched while the engine was OFF/cranking is an opinion: a BMW ECU in
    // low readiness answers 0100 without IAT/oil/MAP bits, and usable() then skips those PIDs
    // for the whole link. Re-read once the engine actually runs. (BMW-customer build)
    bool     maskStale_ = false;
    bool     maskRerun_ = false;
    uint32_t engRunMs_ = 0;

    void publishLink(Link l, const char *msg = "");
    void retryIn(uint32_t ms, State then, const char *msg);
    bool elm(const char *cmd, uint32_t timeoutMs);
    void elmAbortAndSync();
    void loadTarget();
    bool scan(char *macOut, char *nameOut = nullptr, size_t nameCap = 0);
    bool usable(int idx) const;
    void reMask();
    int  nextUsable(const uint8_t *list, uint8_t n, uint8_t &slot);
    int  usableCount(const uint8_t *list, uint8_t n) const;
    void busTiming(uint32_t startUs);
    void forgetBond(const char *mac);
    bool readPid(int idx);
    void pollHv();
    void pollDpf();
    void pollAtf();
    void pollOil22();
    void pollBmwGear();
#if defined(EDITH_SX4_BETA)
    void pollSx4Can2100();
#endif
};
