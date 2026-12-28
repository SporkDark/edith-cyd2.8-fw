// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/obd_source.h"
#include "data/gauge_bus.h"
#include "data/log_tee.h"
#include "data/obd_parse.h"
#include "config.h"
#include <Arduino.h>
#include <BluetoothSerial.h>
#include <Preferences.h>

static BluetoothSerial SerialBT;

// EDITH_LEGACY_SEARCH (test envs only): act exactly like v3.4 on the recovery path —
// pure AUTO retries, no protocol ladder, no post-lock ATDPN, no BT drops. Shipping
// environments never define it. Used to A/B whether our own recovery machinery is what
// wedges vGate-style adapters after the first successful lock.
#ifdef EDITH_LEGACY_SEARCH
#define LEGACY_SEARCH true
#else
#define LEGACY_SEARCH false
#endif

// ---- which adapter ------------------------------------------------------------------
// ELM327 clones go by many Bluetooth names ("OBDII", "OBD2", "V-LINK", "VEEPEAK" …), so
// an exact-name connect missed most of them. Instead: scan, log everything found, take
// the device whose name looks like an OBD adapter, and remember it — up to four of them,
// each with the PIN that actually opened it, most recently used first (NVS kna0..kna3).
// A boot pages that list before it spends 10 s scanning, so a second or third dongle
// works without a reflash.
// Serial:  obd=scan / obd=forget  drop every remembered adapter and scan again
//          obd=AA:BB:CC:DD:EE:FF  use this adapter      obd=pin=0000  fixed PIN
//          obd=list               show what is remembered
// Clones use one of these legacy PINs; without a fixed one (obd=pin=) we cycle through
// OBD_BT_PIN first, then the common ones.
static const char *const kCommonPins[] = { "1234", "0000", "6789", "1111" };
static const char *kPins[5];
static int kPinCount = 0;
static void buildPinList() {
    kPinCount = 0;
    kPins[kPinCount++] = OBD_BT_PIN;
    for (const char *p : kCommonPins) if (strcmp(p, OBD_BT_PIN)) kPins[kPinCount++] = p;
}
volatile uint8_t ObdSource::fastSpeed = 0;
volatile bool ObdSource::bgHunt = false;
volatile bool ObdSource::btUp = false;
volatile bool ObdSource::hvMode = false;
volatile uint8_t ObdSource::hvProfile = HV_PROF_AUTO;
volatile bool ObdSource::dpfMode = false;
volatile uint8_t ObdSource::dpfProfile = DPF_PROF_AUTO;
volatile bool ObdSource::hvBg = false;
volatile bool ObdSource::dpfBg = false;
volatile bool ObdSource::atfBg = false;
uint32_t ObdSource::s_scanMs = 10240;

void ObdSource::setScanBudget(uint32_t ms) { s_scanMs = ms; }

// The controller being up (btUp) only means the radio started; this is the real link.
bool ObdSource::connected() const { return btStarted_ && SerialBT.connected(); }

// Which poll path last brought the controller up, so anything that wants the RAM back
// can tell "radio resident" from "radio finished booting once and was released".
static volatile bool s_radio = false;
bool ObdSource::radioUp() { return s_radio; }
static volatile bool s_retarget = false;    // set by serial commands (core 1)
static volatile bool s_forgetBond = false;  // obd=scan: also drop the pairing key
static volatile bool s_atPending = false;   // at=… : one raw ELM327 command, answered in poll()
static bool s_hasLambda = false;            // true once 0124 wideband lambda answers on this ECU
static char s_atCmd[16];
static volatile uint32_t s_passkey = 1234;  // SSP passkey answer = the PIN being tried

static bool validMac(const char *m) { return obdValidMac(m); }

static int startPinIdx() { return 0; }   // kPins[0] is OBD_BT_PIN

// ---- remembered adapters ----------------------------------------------------------
// The panel sees more than one dongle over a season: the bike's own, a shop spare, one
// borrowed at a track day. Each adapter that actually opened a link is kept here with the
// PIN that worked and its Bluetooth name, most recently used first, in NVS kna0..kna3.
// Per-adapter PINs are the point: with one shared PIN, swapping dongles means starting the
// cycle at the beginning again, and the first wrong PIN is what makes some clones answer a
// pairing with silence.
struct KnownAd { char mac[18]; char pin[17]; char name[24]; bool proven; };
enum { kMaxAd = 4 };
static KnownAd s_ads[kMaxAd];
static uint8_t s_nAd = 0;           // entries held in s_ads
static uint8_t s_adTried = 0;       // entries this hunt has already paged
static const KnownAd *s_curAd = nullptr;   // the entry mac_ came from, null while pairing anew

// Paired at least once ⇒ the ESP stack holds its link key and its PIN is known, so a
// reconnect is a plain page. An entry that only got here from obd=<MAC> or the config seed
// has never answered a pairing and must still get the full PIN cycle.
static bool curBonded() { return s_curAd && s_curAd->proven; }

static void adKey(int i, char *out) { snprintf(out, 8, "kna%d", i); }

// How many failed pages one candidate gets: a bonded entry has a PIN that already worked, so
// one try tells us it simply is not there. A candidate we have never linked gets the whole
// PIN cycle (or three tries of a fixed obd=pin=).
static int failBudgetFor(const char *manualPin, bool bonded) {
    return bonded ? 1 : (manualPin && manualPin[0] ? 3 : kPinCount);
}

static void saveAds() {
    Preferences p;
    if (!p.begin("obd", false)) return;
    char key[8], val[72];
    for (int i = 0; i < kMaxAd; i++) {
        adKey(i, key);
        if (i >= s_nAd) { if (p.isKey(key)) p.remove(key); continue; }
        snprintf(val, sizeof val, "%s|%s|%s|%d", s_ads[i].mac, s_ads[i].pin, s_ads[i].name,
                 s_ads[i].proven ? 1 : 0);
        if (p.getString(key, "") != val) p.putString(key, val);
    }
    p.end();
}

// "AA:BB:CC:DD:EE:FF|1234|OBDII|1" — an empty PIN means "cycle the common ones"; the last
// field is the paired-once flag. Entries written before it existed read back as unproven,
// which costs one longer first attempt, not a broken link.
static void loadAds() {
    s_nAd = 0;
    Preferences p;
    if (!p.begin("obd", false)) return;
    char key[8];
    for (int i = 0; i < kMaxAd; i++) {
        adKey(i, key);
        if (!p.isKey(key)) continue;
        char buf[72];
        strlcpy(buf, p.getString(key, "").c_str(), sizeof buf);
        char *mac = buf, *pin = strchr(mac, '|'), *name = nullptr, *flags = nullptr;
        if (pin) { *pin++ = 0; name = strchr(pin, '|'); }
        if (name) { *name++ = 0; flags = strchr(name, '|'); }
        if (flags) { *flags++ = 0; }
        if (!validMac(mac)) continue;
        memset(&s_ads[s_nAd], 0, sizeof s_ads[s_nAd]);
        strlcpy(s_ads[s_nAd].mac, mac, sizeof s_ads[s_nAd].mac);
        strlcpy(s_ads[s_nAd].pin, pin ? pin : "", sizeof s_ads[s_nAd].pin);
        strlcpy(s_ads[s_nAd].name, name ? name : "", sizeof s_ads[s_nAd].name);
        s_ads[s_nAd].proven = flags && *flags == '1';
        s_nAd++;
    }
    p.end();
}

// NVS only: the RAM list is left alone so poll() can still walk it and delete every pairing
// before loadAds() reloads the now-empty list.
static void clearAds() {
    Preferences p;
    if (!p.begin("obd", false)) return;
    char key[8];
    for (int i = 0; i < kMaxAd; i++) { adKey(i, key); p.remove(key); }
    p.end();
}

static void printAds() {
    if (!s_nAd) { Log.println("[obd] no remembered adapter - the next attempt scans"); return; }
    Log.printf("[obd] remembered adapters (%d, tried in this order):\n", s_nAd);
    for (int i = 0; i < s_nAd; i++)
        Log.printf("[obd]   %d. %s  %-20s PIN %-6s %s\n", i + 1, s_ads[i].mac,
                   s_ads[i].name[0] ? s_ads[i].name : "(no name)",
                   s_ads[i].pin[0] ? s_ads[i].pin : "cycle",
                   s_ads[i].proven ? "paired" : "never paired");
}

// Put an adapter at the front of the list, then write the list to NVS. Called with
// bonded=true by the link-up path (the PIN passed is the one that just worked) and with
// bonded=false for a manual obd=<MAC> pick or the config seed. Empty pin/name keeps what an
// earlier entry for the same MAC proved, and a MAC that has paired once stays paired.
static void putAd(const char *mac, const char *pin, const char *name, bool bonded) {
    int at = -1;
    for (int i = 0; i < s_nAd; i++) if (!strcasecmp(s_ads[i].mac, mac)) { at = i; break; }
    KnownAd e;
    memset(&e, 0, sizeof e);
    strlcpy(e.mac, mac, sizeof e.mac);
    strlcpy(e.pin, (pin && *pin) ? pin : (at >= 0 ? s_ads[at].pin : ""), sizeof e.pin);
    strlcpy(e.name, (name && *name) ? name : (at >= 0 ? s_ads[at].name : ""), sizeof e.name);
    e.proven = bonded || (at >= 0 && s_ads[at].proven);
    const int last = at >= 0 ? at : (s_nAd < kMaxAd ? s_nAd : kMaxAd - 1);
    for (int i = last; i > 0; i--) s_ads[i] = s_ads[i - 1];
    if (at < 0 && s_nAd < kMaxAd) s_nAd++;
    s_ads[0] = e;
    saveAds();
    Log.printf("[obd] remembered %s %s (PIN %s) as adapter 1 of %d\n", e.mac,
               e.name[0] ? e.name : "(no name)", e.pin[0] ? e.pin : "cycle", s_nAd);
}

// Next remembered adapter to page, or null once the list is spent and a scan is due.
static const KnownAd *nextAd() { return s_adTried < s_nAd ? &s_ads[s_adTried++] : nullptr; }

// One raw ELM327 command per call, answered in poll() from the data task (SerialBT is not
// thread-safe, so the serial command only queues it). Exists so the timing registers
// (ATST/ATP2/ATP3) that decide how many requests per second the bus can do can be tried on a
// real car without reflashing: watch the [obd] bus line before and after.
bool ObdSource::sendAt(const char *cmd) {
    const size_t n = strlen(cmd);
    if (n == 0 || n > sizeof(s_atCmd) - 1) return false;
    memcpy(s_atCmd, cmd, n + 1);
    s_atPending = true;
    return true;
}

bool ObdSource::command(const char *line) {
    if (!strncasecmp(line, "list", 4)) { printAds(); return true; }   // read-only: keep the link
    Preferences p;
    if (!p.begin("obd", false)) return false;
    bool ok = true, wipe = false;
    if (!strncasecmp(line, "scan", 4) || !strncasecmp(line, "forget", 6)) {
        p.remove("mac");
        p.remove("pin");          // a remembered PIN is as stale as a remembered MAC
        wipe = true;
        s_forgetBond = true;
    } else if (validMac(line) || (strlen(line) > 17 && validMac(String(line).substring(0, 17).c_str()))) {
        p.putString("mac", String(line).substring(0, 17));
        Log.printf("[obd] adapter set to %.17s\n", line);
    } else if (!strncasecmp(line, "pin=", 4) || !strncasecmp(line, "pin:", 4)) {
        String pin = String(line + 4);
        pin.trim();
        if (pin.length() > 16) { p.end(); Log.println("[obd] PIN is 1-16 characters"); return true; }
        if (pin.length()) p.putString("pin", pin); else p.remove("pin");
        Log.printf("[obd] PIN %s\n", pin.length() ? pin.c_str() : "auto (1234/0000/6789/1111)");
    } else {
        ok = false;
    }
    p.end();
    if (wipe) {
        clearAds();               // its own NVS handle, so after p.end()
        Log.println("[obd] remembered adapters forgotten, scanning on the next attempt");
    }
    if (ok) s_retarget = true;
    return ok;
}

void ObdSource::loadTarget() {
    Preferences p;
    mac_[0] = pin_[0] = 0;
    loadAds();
    s_adTried = 0;
    s_curAd = nullptr;
    char forced[18] = {};
    if (p.begin("obd", false)) {   // read-write: creates the namespace, no NOT_FOUND log on first use
        if (p.isKey("mac")) p.getString("mac", forced, sizeof forced);
        if (p.isKey("pin")) p.getString("pin", pin_, sizeof pin_);
        p.end();
    }
    if (validMac(forced)) {
        // obd=<MAC> is a manual pick: it leads the list, and the plain "mac" key is no
        // longer needed once it is there — leaving it would re-add it on every boot.
        if (p.begin("obd", false)) { p.remove("mac"); p.end(); }
        putAd(forced, pin_[0] ? pin_ : "", "", false);
    }
    if (!validMac(OBD_BT_MAC)) return;      // default: nothing pinned, the list + scan decide
    for (int i = 0; i < s_nAd; i++) if (!strcasecmp(s_ads[i].mac, OBD_BT_MAC)) return;
    putAd(OBD_BT_MAC, OBD_BT_PIN, "", false);   // factory seed, only until the first real link
}

// Scan ~10 s, log every device, return the best OBD-looking one (strongest signal) and,
// when the caller has room for it, its Bluetooth name for the remembered list.
// Older ELM327 clones (Bluetooth 2.0) don't put their name in the inquiry reply, so
// unnamed devices get an explicit remote-name request before we judge them.
bool ObdSource::scan(char *macOut, char *nameOut, size_t nameCap) {
    publishLink(Link::Connecting, "BT SCAN");
    const uint32_t budget = bgHunt ? 3000u : s_scanMs;
    Log.printf("[obd] scanning for Bluetooth Classic devices (%lu s)...\n",
               (unsigned long)(budget / 1000));
    BTScanResults *r = SerialBT.discover(budget);
    if (!r) { Log.println("[obd] scan failed"); return false; }
    int n = r->getCount();
    if (n > 16) n = 16;
    // Static, not local: this runs at the bottom of the Bluetooth page/SDP call chain on the
    // 8 KB "obd" task, and 512 + 249 + 96 bytes of locals here is what tips it into a stack
    // overflow. poll() is the only caller and only ever on that task, so no re-entry is possible.
    static char names[16][32];
    static int rssis[16];
    static BTAddress addrs[16];
    int unnamedAsked = 0;
    for (int i = 0; i < n; i++) {
        BTAdvertisedDevice *d = r->getDevice(i);
        addrs[i] = d->getAddress();
        rssis[i] = d->haveRSSI() ? d->getRSSI() : -999;
        names[i][0] = 0;
        if (d->haveName()) strlcpy(names[i], d->getName().c_str(), sizeof names[i]);
    }
    for (int i = 0; i < n; i++) {
        if (names[i][0] || unnamedAsked >= 6) continue;      // cap: each try can take ~6 s
        unnamedAsked++;
        bool got = false;
        static char rn[ESP_BT_GAP_MAX_BDNAME_LEN + 1];
        SerialBT.invalidateRemoteName();
        SerialBT.requestRemoteName((uint8_t *)addrs[i].getNative());
        // The reply carries no address, and the stack refuses a new request while one is
        // pending (page timeout ~5 s): wait long enough, and stop asking after a timeout so
        // a late answer can't be pinned on the next device.
        for (uint32_t t0 = millis(); millis() - t0 < 6000; delay(50)) {
            if (SerialBT.readRemoteName(rn)) { strlcpy(names[i], rn, sizeof names[i]); got = true; break; }
        }
        if (!got) { SerialBT.invalidateRemoteName(); break; }
    }
    int best = -1, bestRssi = -1000;
    for (int i = 0; i < n; i++) {
        bool obd = obdNameLooksLikeAdapter(names[i], OBD_BT_NAME);
        Log.printf("[obd]   %s  %-20s rssi=%d%s\n", addrs[i].toString(true).c_str(),
                      names[i][0] ? names[i] : "(no name)", rssis[i], obd ? "  <- OBD" : "");
        if (obd && rssis[i] > bestRssi) { best = i; bestRssi = rssis[i]; }
    }
    SerialBT.discoverClear();
    if (best < 0) {
        // The panel is the only instrument at the track, so put the two very different
        // faults on the status bar: "NO DEVICE" is range/power/a dead adapter, while
        // "SAW 4 DEV" proves the radio works and the name filter is what rejected it.
        char note[12];
        if (n == 0) strlcpy(note, "NO DEVICE", sizeof note);
        else snprintf(note, sizeof note, "SAW %d DEV", n);
        publishLink(Link::Error, note);
        Log.printf("[obd] %d device(s), none named like an OBD adapter.\n"
                      "[obd] Pick yours from the list and type  obd=AA:BB:CC:DD:EE:FF\n"
                      "[obd] Nothing at all? The adapter may be BLE-only, unpowered, or a phone is still connected to it.\n", n);
        return false;
    }
    strlcpy(macOut, addrs[best].toString(true).c_str(), 18);
    if (nameOut && nameCap) strlcpy(nameOut, names[best], nameCap);
    return true;
}

// PIDs we read. Index order matters for noData_[] and the queues below.
// AFR comes from the pre-cat switching probe ($14) through obdAfrFromNarrowband(), and the card
// says "AFR~" because that is an estimate off a transfer curve, not a measurement.
// The wideband request ($24) is gone on purpose: a stock Fiesta has no wide-range sensor, so the
// only thing that can answer it here is a cheap ELM327 clone making the number up — and a fake
// answer is worse than an honest estimate, because it wins the derivation and takes the "~" off.
// $14 is asked even when the 0100 bitmask refuses it (see usable()): two dongles on this same car
// logged two different masks, so the mask is an adapter opinion, not a fact about the vehicle.
// What is never asked for: $15 — the probe AFTER the catalytic converter. A warm cat holds it near
// 0.45 V whatever the engine burned upstream, so a curve fitted to that prints 14.7 all day.
enum { P_RPM, P_SPEED, P_COOLANT, P_IAT, P_VOLT, P_HV_SOC, P_HV,
       P_TPS, P_MAP, P_MAF, P_TIMING, P_EGR, P_OIL,
       P_ENGINE_LOAD, P_FUEL_STATUS, P_STFT1, P_LTFT1, P_STFT2, P_LTFT2,
       P_FUEL_PRESS, P_O2_V1, P_LAMBDA1,
       P_PEDAL, P_BARO, P_VOLT_MODULE, P_AMBIENT, P_FUEL_RATE, P_CACT, P_BOOST_CTRL, P_FUEL_LVL,
       P_COUNT };
struct PidDef { const char *cmd; uint8_t pid; Channel ch; };
static const PidDef kPids[] = {
    {"010C", 0x0C, CH_RPM},
    {"010D", 0x0D, CH_SPEED},
    {"0105", 0x05, CH_COOLANT},
    {"010F", 0x0F, CH_IAT},
    {"ATRV", 0x00, CH_VOLTAGE},     // adapter supply-pin reading = battery voltage
    {"015B", 0x5B, CH_HV_SOC},      // hybrids only; skipped unless ECU reports PID support
    {"019A", 0x9A, CH_HV_KW},       // hybrid/EV data; support and formula remain vehicle-specific
    {"0111", 0x11, CH_THROTTLE},    // absolute throttle position, %
    {"010B", 0x0B, CH_MAP},         // manifold absolute pressure, kPa
    {"0110", 0x10, CH_MAF},         // mass airflow rate, g/s
    {"010E", 0x0E, CH_TIMING},      // ignition timing advance, degrees before TDC
    {"012C", 0x2C, CH_EGR},         // commanded EGR, %
    {"015C", 0x5C, CH_OIL},         // engine oil temperature, °C
    {"0104", 0x04, CH_ENGINE_LOAD}, // calculated engine load, %
    {"0103", 0x03, CH_FUEL_STATUS1},// both fuel-system status bytes are published
    {"0106", 0x06, CH_STFT1},       // short-term fuel trim, bank 1, %
    {"0107", 0x07, CH_LTFT1},       // long-term fuel trim, bank 1, %
    {"0108", 0x08, CH_STFT2},       // short-term fuel trim, bank 2, %
    {"0109", 0x09, CH_LTFT2},       // long-term fuel trim, bank 2, %
    {"010A", 0x0A, CH_FUEL_PRESS},  // generic fuel pressure, kPa
    {"0114", 0x14, CH_O2_V1},       // O2 sensor 1 (pre-cat), V — narrowband AFR fallback
    {"0124", 0x24, CH_LAMBDA1},     // wideband O2 sensor 1 lambda — exact AFR source when supported
    {"0149", 0x49, CH_PEDAL},       // accelerator pedal position D, %
    {"0133", 0x33, CH_BARO},        // barometric pressure, kPa
    {"0142", 0x42, CH_VOLTAGE},     // control module voltage, V — preferred over ATRV
    {"0146", 0x46, CH_AMBIENT},     // ambient air temperature, °C
    {"015E", 0x5E, CH_FUEL_RATE},   // engine fuel rate, L/h
    {"0177", 0x77, CH_CACT},        // charge air cooler / intercooler temp, °C
    {"0170", 0x70, CH_MAP},         // boost pressure control fallback (kPa) when 010B unsupported
    {"012F", 0x2F, CH_FUEL_LEVEL},  // fuel tank level, %
};
static_assert(sizeof kPids / sizeof kPids[0] == P_COUNT, "kPids / enum mismatch");
static_assert(P_COUNT <= 32, "noData_[] too small");

// Three queues behind one 6-request cycle, because the ELM327 pipe is the whole budget: one
// request costs 100-300 ms depending on adapter/protocol (the [obd] bus line below measures it).
//   3 × RPM  -> ~2 requests apart, keeps the shift bar usable
//   2 × hot  -> the driver's own inputs, by request of the rider: throttle, load, speed. They
//               must follow the foot, and a 7-queue round-robin gave them one value every ~2 s,
//               which reads as "the gauge lies". Three channels over two slots = every 9 requests.
//               MAP is NOT here on purpose: it rides rest (~14-34 s). Adding it would slow these
//               three from 0.9 s to 1.2 s per value at 100 ms/request (see C:\tmp\check_obd_cycle.py).
//   1 × rest -> everything else, one entry per cycle. Entries this car does not answer are skipped,
//               so the real period is (usable count) × cycle — printed next to the timing.
static const uint8_t kHot[] = {
    P_MAP, P_BOOST_CTRL, P_ENGINE_LOAD, P_MAF, P_FUEL_RATE,
};
static const uint8_t kRest[] = {
    P_TIMING, P_PEDAL,
    P_COOLANT, P_OIL, P_IAT, P_VOLT_MODULE, P_VOLT, P_FUEL_PRESS,
    P_STFT1, P_LTFT1, P_STFT2, P_LTFT2, P_FUEL_STATUS, P_LAMBDA1, P_O2_V1, P_EGR,
    P_BARO, P_AMBIENT, P_HV_SOC, P_HV, P_CACT, P_FUEL_LVL,
};
static constexpr uint8_t kCycleLen = 6;   // 3 RPM (50%) + 2 SPEED (33%) + 1 hot/rest (17%)

// The freshness limits in config.h are arithmetic until a real ELM/ECU pair proves them,
// and that cannot be done on this desk. So measure it in the field: right before a
// channel is republished, its age is the refresh period the scheduler actually achieved.
// If a live run ever lets that cross the limit, the cell was already blanking to "--"
// between real answers — say so once per tier and name the define to raise.
static uint32_t s_stalePeak[2];
static bool     s_staleSaid[2];
static uint16_t s_busN;
static uint32_t s_busSumUs, s_busMinUs, s_busMaxUs;

static void watchStaleness(Channel ch) {
    const uint32_t age = bus::ageMs(ch);
    // UINT32_MAX = never answered yet; >= 120 s = the run was interrupted (link drop,
    // ignition cycle) where "--" is the honest answer, not a threshold problem. It has to sit
    // above DATA_STALE_SLOW_MS, otherwise a full 23-PID rest sweep on a 400 ms link (55 s)
    // looks like an interruption and the blink that actually happened goes unreported.
    if (age == UINT32_MAX || age >= 120000u) return;
    const int tier = isSlowChannel(ch) ? 1 : 0;
    if (age > s_stalePeak[tier]) s_stalePeak[tier] = age;
    const uint32_t limit = tier ? DATA_STALE_SLOW_MS : DATA_STALE_FAST_MS;
    if (age >= limit && !s_staleSaid[tier]) {
        s_staleSaid[tier] = true;
        Log.printf("[obd] %s channel was %lu ms old between real replies, past "
                   "DATA_STALE_%s_MS=%lu (worst %lu ms) - that cell blinked \"--\"\n",
                   tier ? "rest" : "hot", (unsigned long)age, tier ? "SLOW" : "FAST",
                   (unsigned long)limit, (unsigned long)s_stalePeak[tier]);
    }
}

// How long to sit out before the next page. A dongle that only wakes when the key turns has
// to be found quickly, so the first misses stay at 2 s; after that double up to 30 s, because
// an adapter that has ignored four PINs is not going to answer in the next two seconds — and
// every page that ends in "SDP status:1" walks through bluedroid's discovery callback again,
// which is the loop the panel dies in (measured 3.1.5t: IllegalInstruction on the "obd" task
// after 22 failed pages in six minutes, registers full of junk = a call through a bad pointer).
static uint32_t backoffMs(uint8_t fails) {
    uint32_t ms = 2000;
    for (uint8_t i = 1; i < fails && ms < 30000; i++) ms *= 2;
    return ms > 30000 ? 30000 : ms;
}

void ObdSource::publishLink(Link l, const char *msg) {
    if (bgHunt && state_ != S_RUN) return;
    bus::setLink(l, msg);
}

void ObdSource::retryIn(uint32_t ms, State then, const char *msg) {
    publishLink(Link::Error, msg);
    waitUntil_ = millis() + ms;
    after_ = then;
    state_ = S_WAIT;
}

void ObdSource::begin() {
    state_ = S_BT_START;
    hotSlot_ = restSlot_ = 0;
    tick_ = 0;
    crankTick_ = 0;
    lastRpm_ = -1.0f;
    lastRpmMs_ = 0;
    maskStale_ = false;
    maskRerun_ = false;
    engRunMs_ = 0;
    brand_ = BRAND_UNKNOWN;
    vin_[0] = 0;
    voltFromEcu_ = false;
    hvHeaderDirty_ = false;
    hvCurHeader_ = 0;
    hvAutoIdx_ = HV_PROF_TOY_G3;
    hvAutoFail_ = 0;
    hvStep_ = 0;
    hvCycleOk_ = false;
    hvState_ = HvBatteryState{};
    dpfCurHeader_ = 0;
    dpfAutoIdx_ = DPF_PROF_RENAULT;
    dpfAutoFail_ = 0;
    dpfStep_ = 0;
    dpfCycleOk_ = false;
    dpfState_ = DpfState{};
    lastBgHvMs_ = 0;
    lastBgDpfMs_ = 0;
    lastBgAtfMs_ = 0;
    atfLocked_ = -1;
    atfProbe_ = 0;
    lastBgOilMs_ = 0;
    oil22Locked_ = -1;
    oil22Fails_ = 0;
    bmwGearState_ = 0;
    bmwGearFails_ = 0;
    lastBmwGearMs_ = 0;
    memset(s_stalePeak, 0, sizeof s_stalePeak);      // fresh rate readout for this run
    memset(s_staleSaid, 0, sizeof s_staleSaid);
    s_busN = 0; s_busSumUs = s_busMinUs = s_busMaxUs = 0;
    buildPinList();
    pinIdx_ = startPinIdx();
    macFails_ = 0;
    nodataRun_ = 0;
    memset(pidMask_, 0, sizeof pidMask_);
    s_retarget = false;
    loadTarget();
    errors_ = 0;
    memset(noData_, 0, sizeof noData_);
    publishLink(Link::Connecting, "BT START");
}

void ObdSource::end() {
    if (btStarted_) {
        SerialBT.disconnect();
        SerialBT.end();
        btStarted_ = false;
        s_radio = false;
    }
}

// Send a command, collect the reply up to the '>' prompt. The reply is stored
// upper-case with spaces/CR/LF removed, e.g. "410C1AF8". Returns false on timeout.
// A leading repeat of the command itself is the adapter echoing what we typed, not an
// answer: until ATE0 takes effect every clone sends it, and glued in front of the reply
// it hid the "OK" from init — the black clone's ATE0 line is really "ATE0OK", which read
// as "no OK" and stopped the whole link at S_INIT while the dongle was fine.
bool ObdSource::elm(const char *cmd, uint32_t timeoutMs) {
    while (SerialBT.available()) SerialBT.read();
    SerialBT.print(cmd);
    SerialBT.print('\r');
    size_t n = 0, lineStart = 0;
    uint32_t t0 = millis();
    bool prompt = false;
    while (!prompt && millis() - t0 < timeoutMs) {
        while (SerialBT.available()) {
            char c = (char)SerialBT.read();
            if (c == '>') { prompt = true; break; }
            if (c == '\r' || c == '\n') { lineStart = n; continue; }
            if (c == ' ' || c == 0) continue;
            // multi-frame CAN replies number their lines "0:", "1:" …: drop the numbers so
            // the payload reads as one hex string ("BUS INIT:" etc. are longer, untouched)
            if (c == ':' && n == lineStart + 1) { n = lineStart; continue; }
            if (n < sizeof(resp_) - 1) resp_[n++] = (char)toupper((unsigned char)c);
        }
        delay(2);
    }
    resp_[n] = 0;
    lastReplyMs_ = millis() - t0;
    lastBytes_ = (uint16_t)n;
    size_t cl = strlen(cmd);
    if (cl && !strncasecmp(resp_, cmd, cl)) memmove(resp_, resp_ + cl, strlen(resp_) - cl + 1);
    return prompt;
}

// Ensure the ELM327 is idle at its '>' prompt before switching protocols after a timeout.
// Without this, any command sent while ELM is still in "SEARCHING..." / "BUS INIT..." is
// swallowed as a search-abort character ("STOPPED>") instead of executing.
void ObdSource::elmAbortAndSync() {
    if (!SerialBT.connected()) return;
    delay(25);
    while (SerialBT.available()) SerialBT.read();
    SerialBT.print('\r');
    uint32_t t0 = millis();
    bool sawPrompt = false;
    while (millis() - t0 < 1500) {
        while (SerialBT.available()) {
            if ((char)SerialBT.read() == '>') sawPrompt = true;
        }
        if (sawPrompt) break;
        delay(5);
    }
    delay(35);
    while (SerialBT.available()) SerialBT.read();
}

// Returns true if the request got a valid answer (published) or a clean "NO DATA".
bool ObdSource::readPid(int idx) {
    const PidDef &d = kPids[idx];
    const uint32_t tmo = isKline_ ? 1600u : OBD_CMD_TIMEOUT_MS;
    if (!elm(d.cmd, tmo)) {
        if (isKline_) elmAbortAndSync();
        return false;
    }
    float v;
    if (d.pid == 0) {                                   // ATRV -> "13.9V"
        if (obdParseVolt(resp_, v) == OBD_OK) { noData_[idx] = 0; bus::publish(d.ch, v); }
        else if (noData_[idx] < 255) noData_[idx]++;
        return true;
    }
    if (d.pid == 0x03) {
        float status1, status2;
        switch (obdParseFuelStatus(resp_, status1, status2)) {
            case OBD_OK:
                noData_[idx] = 0;
                nodataRun_ = 0;
                searchFails_ = 0;      // ECU actually answered with data: the lock was real
                bus::publish(CH_FUEL_STATUS1, status1);
                bus::publish(CH_FUEL_STATUS2, status2);
                return true;
            case OBD_NODATA:
                if (noData_[idx] < 255) noData_[idx]++;
                if (nodataRun_ < 255) nodataRun_++;
                return true;
            default:
                if (strstr(resp_, "41")) return true; // valid Mode 41 frame, ignore sensor-specific sentinel without dropping ECU
                return false;
        }
    }
    if (d.pid == 0x9A) {
        float volts, amps;
        switch (obdParseHybrid(resp_, volts, amps)) {
            case OBD_OK:     noData_[idx] = 0; nodataRun_ = 0; searchFails_ = 0;
                             bus::publish(CH_HV_KW, volts * amps * HV_CURRENT_SIGN / 1000.0f);
                             return true;
            case OBD_NODATA: if (noData_[idx] < 255) noData_[idx]++;
                             return true;
            default:         if (strstr(resp_, "41")) return true;
                             return false;
        }
    }
    switch (obdParsePid(resp_, d.pid, v)) {
        case OBD_OK:
            noData_[idx] = 0;
            nodataRun_ = 0;
            searchFails_ = 0;          // decoded ECU value: link is genuinely live
            watchStaleness(d.ch);
            bus::publish(d.ch, v);
            if (d.ch == CH_RPM) {
                lastRpm_ = v; lastRpmMs_ = millis();
                if (maskStale_) {           // armed at link with engine off
                    if (v >= 450.0f) {
                        if (!engRunMs_) engRunMs_ = millis();
                        else if (millis() - engRunMs_ >= 3000) maskRerun_ = true;
                    } else {
                        engRunMs_ = 0;
                    }
                }
            }
            if (d.pid == 0x42) voltFromEcu_ = true;   // ECU voltage beats the adapter's ATRV
            // AFR is derived, never asked for: off the pre-cat switching probe's voltage curve.
            // It is an estimate, not a measurement — a switching sensor is a switch, and in closed
            // loop the ECU dithers it across stoich, so the cell carries "AFR~" (gauge_model sets
            // that whenever CH_LAMBDA1 is not fresh, which on this car is always). Under 0.05 V
            // the probe is not making oxygen decisions yet (cold / fuel cut) and the clamped 19.0
            // from the curve would be a lie, so nothing is published.
            if (d.pid == 0x24) { s_hasLambda = true; bus::publish(CH_AFR, obdAfrFromLambda(v, AFR_STOICH)); }
            if (d.pid == 0x14 && v >= 0.05f && !s_hasLambda)
                bus::publish(CH_AFR, obdAfrFromNarrowband(v));
            return true;
        case OBD_NODATA: if (noData_[idx] < 255) noData_[idx]++;
                         if (nodataRun_ < 255) nodataRun_++;
                         return true;
        default:         if (strstr(resp_, "7F01") || strstr(resp_, "41")) {
                             if (noData_[idx] < 255) noData_[idx]++;
                             return true; // ECU alive; unsupported/0xFF sentinel retires probe cleanly
                         }
                         return false;
    }
}

// A stale link key (adapter re-paired with a phone, or it forgot ours) makes every
// connect fail no matter which PIN; dropping the bond forces a fresh pairing.
void ObdSource::forgetBond(const char *mac) {
    // deleteBondedDevice() is a bare esp_bt_gap_remove_bond_device() — no isReady() guard,
    // and this path reaches it for a MAC that has never paired at all most of the time.
    // Ask the controller first: nothing bonded means there is nothing to drop, and one less
    // dive into bluedroid per failed page (the failed-page loop is where the panel crashes).
    if (esp_bt_gap_get_bond_device_num() <= 0) return;
    BTAddress a{String(mac)};
    if (SerialBT.deleteBondedDevice((uint8_t *)a.getNative()))
        Log.printf("[obd] pairing with %s removed\n", mac);
}

// Without a 0100 bitmask (some ECUs answer it oddly) fall back to the NO DATA counter.
bool ObdSource::usable(int idx) const {
    uint8_t pid = kPids[idx].pid;
    if (pid == 0) return !voltFromEcu_;                    // ATRV: adapter itself, unless 0142 works
    // Ask for O2 (0114), Ambient (0146), and Oil Temp (015C) even when the 0100/0140 bitmask
    // hides them: some dongles/ECUs omit these bits while still answering the PID directly.
    // Three NO DATA / 7F01 / invalid replies retire the request for this link-up.
    if (pid == 0x14 || pid == 0x46 || pid == 0x5C) return noData_[idx] < 3;
    if (pid == 0x70 && usable(P_MAP)) return false; // only use 0170 boost fallback when 010B MAP unsupported
    if (pidMask_[0]) {
        int pg = (pid - 1) / 0x20;
        return pg < 5 && obdPidSupported(pidMask_[pg], pid, pg * 0x20);
    }
    return noData_[idx] < 3;
}

// Round-robin over one queue, returning the next entry this car supports (-1: none).
int ObdSource::nextUsable(const uint8_t *list, uint8_t n, uint8_t &slot) {
    for (uint8_t i = 0; i < n; i++) {
        int idx = list[slot];
        slot = (uint8_t)((slot + 1) % n);
        if (usable(idx)) return idx;
    }
    return -1;
}

int ObdSource::usableCount(const uint8_t *list, uint8_t n) const {
    int c = 0;
    for (uint8_t i = 0; i < n; i++) if (usable(list[i])) c++;
    return c;
}

// One line per 30 requests. Every cadence choice — what earns a hot slot, where the staleness
// gates sit — should come from these numbers instead of the "a clone answers in 100 ms" folklore:
// a clone on CAN and a real ELM on K-Line differ by ~3x, and that factor is exactly what makes
// the throttle gauge either follow the foot or arrive two seconds after it.
void ObdSource::busTiming(uint32_t startUs) {
    const uint32_t dt = micros() - startUs;
    if (dt > 5000000) return;                       // micros() wrapped (~72 min): not a sample
    if (s_busN == 0 || dt < s_busMinUs) s_busMinUs = dt;
    if (dt > s_busMaxUs) s_busMaxUs = dt;
    s_busSumUs += dt;
    if (++s_busN < 30) return;
    uint32_t avgMs = s_busSumUs / s_busN / 1000;
    if (avgMs == 0) avgMs = 1;
    const uint32_t cycleMs = avgMs * kCycleLen;
    // A hot channel gets one slot per 6-request cycle (unless fastSpeed gives it to SPEED),
    // and rest gets one slot per cycle.
    const int hotN = usableCount(kHot, sizeof kHot), restN = usableCount(kRest, sizeof kRest);
    const uint32_t hotMs  = cycleMs * (uint32_t)(hotN > 0 ? hotN : 1);
    const uint32_t restMs = cycleMs * (uint32_t)(restN > 0 ? restN : 1);
    const uint32_t dsPerS = 10000u / avgMs;          // requests/s, one decimal, no float printf
    Log.printf("[obd] bus %lu ms/req (min %lu max %lu) = %lu.%lu/s | cycle %lu ms, "
               "hot every %lu ms (%d), rest every %lu ms (%d)\n",
               (unsigned long)avgMs, (unsigned long)(s_busMinUs / 1000),
               (unsigned long)(s_busMaxUs / 1000), (unsigned long)(dsPerS / 10),
               (unsigned long)(dsPerS % 10), (unsigned long)cycleMs,
               (unsigned long)hotMs, hotN, (unsigned long)restMs, restN);
    s_busN = 0; s_busSumUs = s_busMinUs = s_busMaxUs = 0;
}

// One-shot mask refresh for a link that opened with the engine off: re-read 0100 (+ the
// supported-page chain) and restart the NO DATA counts, so PIDs the sleeping ECU hid are
// polled again. Runs from S_RUN only; never touches search/ladder state.
void ObdSource::reMask() {
    Log.println("[obd] engine running after cold link - re-reading 0100 mask");
    elmAbortAndSync();
    if (!elm("0100", 4000)) return;
    uint32_t fresh[5] = {};
    fresh[0] = obdSupportedPids(resp_);
    for (int pg = 1; pg < 5 && (fresh[pg - 1] & 1); pg++) {
        char cmd[5];
        snprintf(cmd, sizeof cmd, "01%02X", pg * 0x20);
        if (!elm(cmd, 3500)) break;
        fresh[pg] = obdSupportedPidsPage(resp_, pg * 0x20);
    }
    memcpy(pidMask_, fresh, sizeof pidMask_);
    memset(noData_, 0, sizeof noData_);
    Log.printf("[obd] fresh mask PIDs 01-A0: %08lX %08lX %08lX %08lX %08lX\n",
               (unsigned long)pidMask_[0], (unsigned long)pidMask_[1], (unsigned long)pidMask_[2],
               (unsigned long)pidMask_[3], (unsigned long)pidMask_[4]);
}

void ObdSource::poll() {
    if (s_retarget) {                       // obd=… typed: drop the link, reconnect to the new target
        s_retarget = false;
        // obd=forget on a panel that knows four dongles has to unpair all of them: a stale
        // link key for a MAC that gets re-used later breaks the next pairing for good.
        if (s_forgetBond && btStarted_) {
            for (int i = 0; i < s_nAd; i++) forgetBond(s_ads[i].mac);
            if (mac_[0]) forgetBond(mac_);
        }
        s_forgetBond = false;
        loadTarget();
        pinIdx_ = startPinIdx();
        macFails_ = 0;
        if (btStarted_) {
            if (SerialBT.connected()) SerialBT.disconnect();
            state_ = S_CONNECT;
        }
    }
    if (s_atPending) {                      // at=… : raw command, run here so only this task holds SerialBT
        s_atPending = false;
        char cmd[16];
        memcpy(cmd, (const char *)s_atCmd, sizeof cmd);
        if (state_ != S_RUN || !btStarted_) {
            Log.println("[at] link is not live - select OBD and wait for data first");
        } else {
            const uint32_t t0 = micros();
            const bool answered = elm(cmd, 2000);
            Log.printf("[at] %s -> '%s' %s (%lu ms)\n", cmd, resp_,
                       answered ? "" : "TIMEOUT", (unsigned long)((micros() - t0) / 1000));
        }
    }
    switch (state_) {
    case S_WAIT:
        if ((int32_t)(millis() - waitUntil_) >= 0) state_ = after_;
        else delay(20);
        break;

    case S_BT_START:
        // master mode; BLE disabled to leave RAM for the display
        // Newer adapters use Secure Simple Pairing: accept "just works"/numeric comparison
        // (we chose this device ourselves) and answer a passkey request with the PIN.
        SerialBT.onConfirmRequest([](uint32_t) { SerialBT.confirmReply(true); });
        SerialBT.onKeyRequest([]() { SerialBT.respondPasskey(s_passkey); });
#if defined(EDITH_BLE_POC)
        if (!SerialBT.begin("E.D.I.T.H", true, false)) { retryIn(3000, S_BT_START, "BT FAIL"); break; }
#else
        if (!SerialBT.begin("E.D.I.T.H", true, true)) { retryIn(3000, S_BT_START, "BT FAIL"); break; }
#endif
        SerialBT.setPin(OBD_BT_PIN, strlen(OBD_BT_PIN));
        btStarted_ = true;
        btUp = true;
        s_radio = true;
        state_ = S_CONNECT;
        break;

    case S_CONNECT: {
        // Candidates, in the order that keeps a normal boot short: the adapter already being
        // worked on, then the other ones on the remembered list, and only then a scan for
        // something new. A list entry that has paired once (curBonded()) carries the PIN that
        // opened it, so one page attempt with a short wait is enough — a dongle that is
        // switched off or at home then costs seconds instead of holding the whole hunt up.
        char target[18], foundName[24] = {};
        if (mac_[0] && macFails_ < failBudgetFor(pin_, curBonded())) {
            strlcpy(target, mac_, sizeof target);
        } else if (const KnownAd *a = nextAd()) {
            s_curAd = a;
            macFails_ = 0;
            strlcpy(mac_, a->mac, sizeof mac_);
            strlcpy(target, mac_, sizeof target);
            Log.printf("[obd] trying remembered adapter %d of %d: %s %s\n",
                       s_adTried, s_nAd, a->name[0] ? a->name : "(no name)", a->mac);
        } else if (scan(target, foundName, sizeof foundName)) {
            strlcpy(mac_, target, sizeof mac_);      // RAM only; the list saves it once it links
            s_curAd = nullptr;
            macFails_ = 0;
        } else {
            // Nothing answered and the list is spent: start the next round back at its front,
            // because a dongle often only gets powered after the key is on.
            mac_[0] = 0;
            macFails_ = 0;
            s_adTried = 0;
            s_curAd = nullptr;
            retryIn(bgHunt ? 10000 : 3000, S_CONNECT, "NO ADAPTER");
            break;
        }
        const int maxFails = failBudgetFor(pin_, curBonded());
        const char *pin = pin_[0] ? pin_
                      : (curBonded() && s_curAd->pin[0]) ? s_curAd->pin : kPins[pinIdx_];
        SerialBT.setPin(pin, strlen(pin));
        s_passkey = strtoul(pin, nullptr, 10);
        publishLink(Link::Connecting, curBonded() ? "BT LINK" : "BT PAIRING");
        Log.printf("[obd] connecting to %s (PIN %s)%s\n", target, pin,
                   curBonded() ? " [bonded]" : "");
        // A never-linked candidate needs room for Secure Simple Pairing plus the SDP lookup of
        // the RFCOMM channel — 10 s, not 5: a too-short wait turns a slow success into a failed
        // attempt that also advances the PIN cycle. A bonded one only has to page.
        const uint32_t linkMs = curBonded() ? 4000 : 10000;
        const uint32_t tPage = millis();
        bool ok = SerialBT.connect(BTAddress(target)) && SerialBT.connected(linkMs);
        Log.printf("[obd] page to %s took %lu ms -> %s\n", target,
                   (unsigned long)(millis() - tPage), ok ? "LINK UP" : "FAILED");
        if (!ok) {
            // Close whatever the stack half-opened before paging again: a stale RFCOMM
            // socket makes the adapter think it already has a client, and it then ignores
            // or immediately drops the next page — the "connects sometimes" symptom.
            SerialBT.disconnect();
            if (!pin_[0] && !(curBonded() && s_curAd->pin[0])) pinIdx_ = (pinIdx_ + 1) % kPinCount;
            if (macFails_ < 255) macFails_++;
            // Only a candidate that has never linked loses its pairing after a full PIN cycle.
            // Dropping a working adapter's bond on one missed page would turn a garage dongle
            // that is simply switched off into a re-pair next time.
            if (macFails_ == maxFails && !curBonded()) forgetBond(target);
            retryIn(backoffMs(macFails_), S_CONNECT, "NO ADAPTER");
            break;
        }
        const char *adName = (s_curAd && s_curAd->name[0]) ? s_curAd->name : foundName;
        Log.printf("[obd] bluetooth connected to %s (%s)\n",
                   adName[0] ? adName : "(no name)", target);
        // To the front of the remembered list with the PIN that just worked, so the next boot
        // pages this one first and does not have to discover its PIN all over again.
        putAd(target, pin, adName, true);
        s_curAd = &s_ads[0];
        s_adTried = 1;
        macFails_ = 0;
        state_ = S_INIT;
        break;
    }

    case S_INIT: {
        isKline_ = false;
        publishLink(Link::Connecting, "ELM INIT");
        // reset; reply is the version banner. Slow clones may answer after the timeout, so
        // swallow anything late before ATE0, or its '>' would end the ATE0 read early.
        if (!elm("ATZ", 5000)) {
            uint32_t swallowed = 0;
            for (uint32_t t0 = millis(); millis() - t0 < 500; delay(10))
                while (SerialBT.available()) { SerialBT.read(); swallowed++; }
            Log.printf("[obd] ATZ no prompt (late bytes after window: %lu)\n", (unsigned long)swallowed);
        }
        Log.printf("[obd] ATZ -> '%s' (%u bytes, %lu ms)\n", resp_, lastBytes_, (unsigned long)lastReplyMs_);
        // Cheap "v2.1" mini clones don't implement every AT command and answer "?" to some.
        // The black clone the phone app talks to happily answers ">ELMS327 v1.5"-style and
        // simply takes longer than one command window: the '>' prompt is the proof the dongle
        // accepted the line, so require that and treat a missing "OK" as a logged oddity.
        // Demanding the literal "OK" inside 800 ms is what stopped this clone at S_INIT.
        if (!elm("ATE0", 3000)) {
            Log.printf("[obd] init failed, ATE0 no prompt -> '%s' (%u bytes, %lu ms)\n",
                       resp_, lastBytes_, (unsigned long)lastReplyMs_);
            if (!SerialBT.connected()) { retryIn(2000, S_CONNECT, "BT LOST"); break; }
            retryIn(2000, S_INIT, "ELM ERROR");
            break;
        }
        if (!strstr(resp_, "OK"))
            Log.printf("[obd] ATE0 answered '%s' without OK, continuing\n", resp_);
        else
            Log.printf("[obd] ATE0 -> '%s' (%u bytes, %lu ms)\n", resp_, lastBytes_, (unsigned long)lastReplyMs_);
        // iCar Pro (ELM327-class full board): set a tight, echo-off base first.
        // AT AT1 auto-tiles multi-frame CAN replies so a 12-byte response arrives as
        // one block instead of several small reads (faster + fewer link blips).
        // The EDITH_ELM_V37_TIMING set instead forces AUTO protocol (ATSP0) and widens
        // the reply window (ATAT1/ATST32) for slow K-line replies — see regression note below.
        // Cheap clones answer '?' to unknown commands - log and move on.
        // v3.4 base timing is the proven-stable set: a Suzuki KWP + vGate link that was
        // solid on v3.7's predecessors dropped repeatedly after the ATAT1/ATST32/ATSP0
        // switch. The newer set stays available behind EDITH_ELM_V37_TIMING for A/B tests.
        // Standard ELM327 adaptive AUTO init set: ATSP0 resets any previously pinned
        // protocol, ATAT1/ATST32 (~200 ms) avoids cutting off slow-wake / restart ECUs.
        static const char *const opt[] = {"ATS1", "ATL0", "ATH0", "ATAT1", "ATST32", "ATSP0"};
        for (const char *c : opt) {
            // 2 s: a slow clone does support these, it just takes longer than one fast window.
            if (!elm(c, 2000) || !strstr(resp_, "OK")) {
                Log.printf("[obd] %s not supported ('%s', %u bytes, %lu ms), continuing\n",
                           c, resp_, lastBytes_, (unsigned long)lastReplyMs_);
            }
        }
        state_ = S_SEARCH;
        break;
    }

    case S_SEARCH:
        // First real request makes the ELM auto-detect the protocol ("SEARCHING...").
        publishLink(Link::Connecting, "ECU SEARCH");
        {
            isKline_ = false;
            bool has0100Mask = false;
            bool canLadderRan = false;
            bool klineLadderRan = false;
            char maskResp[256] = {};

#if defined(EDITH_SX4_BETA)
            // Fast direct lock for Suzuki SX4 (33920-81K3 CAN 11-bit 500k Mode 2100 stream).
            sx4Can2100_ = false;
            sx4Fails_ = 0;
            if (SerialBT.connected()) {
                publishLink(Link::Connecting, "SX4 2100");
                elm("ATSP6", 1500);
                elm("ATH0", 1000);
                elm("ATSH 7E0", 1000);
                elm("ATCRA 7E8", 1000);
                elm("ATAT1", 1000);
                elm("ATST32", 1000);
                if (elm("2100", 2500)) {
                    SuzukiCan2100Data sx = {};
                    if (obdParseSuzukiCan2100(resp_, sx) == OBD_OK) {
                        sx4Can2100_ = true;
                        brand_ = BRAND_SUZUKI;
                        errors_ = 0;
                        nodataRun_ = 0;
                        searchFails_ = 0;
                        Log.printf("[sx4] CAN 2100 LOCKED! rpm=%.0f batt=%.2fV ect=%.0fC iat=%.0fC maf=%.2f\n",
                                   sx.rpm, sx.battV, sx.coolantC, sx.iatC, sx.maf);
                        publishLink(Link::Live, "SX4 2100");
                        state_ = S_RUN;
                        break;
                    }
                }
                // Restore broadcast filter before normal 0100 fallback
                elm("ATCRA", 800);
                elm("ATAR", 800);
                elm("ATSH 7DF", 800);
                elm("ATSP0", 1500);
            }
#endif

            const uint32_t autoTmo = (searchFails_ == 1) ? 22000u : 18000u;
            if (elm("0100", autoTmo) && strstr(resp_, "4100")) {
                has0100Mask = true;
                strlcpy(maskResp, resp_, sizeof maskResp);
            }

            bool foundEcu = has0100Mask;

            // Explicit CAN fallback (rounds 3+, safe: does not touch K-Line/ATFI).
            if (!foundEcu && !LEGACY_SEARCH && searchFails_ >= 2 && SerialBT.connected()) {
                canLadderRan = true;
                struct CanTry { const char *sp; const char *hdr; const char *label; };
                static const CanTry kCanTries[] = {
                    { "ATSP6", nullptr,    "CAN 11B" },
                    { "ATSP6", "ATSH 7E0", "CAN 7E0" },
                    { "ATSP7", nullptr,    "CAN 29B" },
                    { "ATSP8", nullptr,    "CAN 250" },
                    { "ATSP9", nullptr,    "CAN 29B250" },
                };
                for (const CanTry &ct : kCanTries) {
                    if (!SerialBT.connected()) break;
                    elmAbortAndSync();
                    publishLink(Link::Connecting, ct.label);
                    elm(ct.sp, 2000);
                    if (ct.hdr) elm(ct.hdr, 1200);
                    if (elm("0100", 4000) && strstr(resp_, "4100")) {
                        foundEcu = true;
                        has0100Mask = true;
                        strlcpy(maskResp, resp_, sizeof maskResp);
                        break;
                    }
                    if (ct.hdr) elm("ATSH 7DF", 1000);
                }
            }

            // Universal K-Line fallback (enabled on all builds: only runs when ATSP0/CAN 0100 fails).
            // Covers ISO 14230-4 KWP2000 Fast (ATSP5), KWP 5-Baud (ATSP4), and ISO 9141-2 (ATSP3).
            if (!foundEcu && !LEGACY_SEARCH && searchFails_ >= 3 && SerialBT.connected()) {
                klineLadderRan = true;
                struct KProto { const char *cmd; const char *label; };
                static const KProto kProtos[] = {
                    { "ATSP5", "KWP FAST" },
                    { "ATSP4", "KWP 5BAUD" },
                    { "ATSP3", "ISO 9141" },
                };
                for (const KProto &kp : kProtos) {
                    if (!SerialBT.connected()) break;
                    elmAbortAndSync();
                    elm("ATD", 1500);
                    elm("ATE0", 1500);
                    elm("ATL0", 1200);
                    elm("ATH0", 1200);
                    publishLink(Link::Connecting, kp.label);
                    Log.printf("[obd] K-Line fallback trying %s\n", kp.cmd);
                    elm(kp.cmd, 2000);
                    elm("ATIB10", 1500);   // 10.4 kbps ISO/KWP baud
                    elm("ATKW0", 1500);    // accept non-standard Suzuki/JDM keybytes
                    // Only pass ATIIA33 on 5-baud protocols (ATSP3/4); on ATSP5 fast-init some adapters reject it
                    if (strcmp(kp.cmd, "ATSP5") != 0) {
                        elm("ATIIA33", 1500);
                    }
                    elm("ATAT1", 1500);
                    elm("ATST64", 1500);   // ~400 ms wait so slow K-Line frames aren't cut off
                    if (elm("0100", 12000) && strstr(resp_, "4100")) {
                        foundEcu = true;
                        has0100Mask = true;
                        isKline_ = true;
                        strlcpy(maskResp, resp_, sizeof maskResp);
                        break;
                    }
                    Log.printf("[obd] %s 0100 -> '%s' (%u bytes, %lu ms)\n",
                               kp.cmd, resp_, lastBytes_, (unsigned long)lastReplyMs_);
                    // Some older K-Line ECUs finish bus init (NODATA, not ERROR) without 0100 mask
                    if (SerialBT.connected() && !strstr(resp_, "ERROR") && !strstr(resp_, "UNABLE")) {
                        if (elm("010C", 3000) && strstr(resp_, "410C")) {
                            foundEcu = true;
                            has0100Mask = false;
                            isKline_ = true;
                            break;
                        }
                    }
                }
            }

            // Suzuki SX4 / Swift / JDM Physical KWP2000 Fast-Init & 5-Baud Physical fallback:
            // ATFI is the command clones least survive (test-mode latch), so it only runs after
            // the standard K-Line pass has failed (searchFails_ >= 4).
            if (!foundEcu && !LEGACY_SEARCH && searchFails_ >= 4 && SerialBT.connected()) {
                klineLadderRan = true;
                struct SzTry { const char *sh; const char *wm; };
                static const SzTry kSzTries[] = {
                    { "ATSH8110F1", "ATWM8110F13E" },
                    { "ATSH8111F1", "ATWM8111F13E" },
                    { "ATSH8010F1", "ATWM8010F13E" },
                };
                for (const SzTry &sz : kSzTries) {
                    if (!SerialBT.connected()) break;
                    elmAbortAndSync();
                    elm("ATD", 1500);
                    elm("ATE0", 1500);
                    elm("ATL0", 1200);
                    elm("ATH0", 1200);
                    publishLink(Link::Connecting, "SUZUKI KWP");
                    Log.printf("[obd] Suzuki KWP physical init trying %s (%s)\n", sz.sh, sz.wm);
                    elm("ATSP5", 2000);
                    elm("ATIB10", 1500);
                    elm("ATKW0", 1500);
                    elm("ATAT1", 1500);
                    elm("ATST64", 1500);
                    elm(sz.sh, 1500);
                    // Send ATFI BEFORE enabling ATWM keep-alive (vGate/ELM327 can fail init if ATWM runs first)
                    elm("ATFI", 4500);     // force 25ms K-Line fast-init + StartCommunication
                    Log.printf("[obd] %s ATFI -> '%s' (%lu ms)\n",
                               sz.sh, resp_, (unsigned long)lastReplyMs_);
                    elm(sz.wm, 1500);      // physical KWP TesterPresent (3E) matching ECU address
                    elm("ATSW32", 1500);   // ~1.0s KWP keep-alive wakeup
                    if (elm("0100", 5000) && strstr(resp_, "4100")) {
                        foundEcu = true;
                        has0100Mask = true;
                        isKline_ = true;
                        strlcpy(maskResp, resp_, sizeof maskResp);
                        break;
                    }
                    if (SerialBT.connected() && elm("010C", 3000) && strstr(resp_, "410C")) {
                        foundEcu = true;
                        has0100Mask = false;
                        isKline_ = true;
                        break;
                    }
                }
            }

            // Suzuki 5-Baud Physical Address fallback (ATIIA10 / ATIIA11 on ATSP4)
            if (!foundEcu && !LEGACY_SEARCH && searchFails_ >= 4 && SerialBT.connected()) {
                klineLadderRan = true;
                static const char *const kSzAddrs[] = { "ATIIA10", "ATIIA11" };
                for (const char *ia : kSzAddrs) {
                    if (!SerialBT.connected()) break;
                    elmAbortAndSync();
                    elm("ATD", 1500);
                    elm("ATE0", 1500);
                    elm("ATL0", 1200);
                    elm("ATH0", 1200);
                    publishLink(Link::Connecting, "SUZUKI 5B");
                    elm("ATSP4", 2000);
                    elm("ATIB10", 1500);
                    elm("ATKW0", 1500);
                    elm("ATAT1", 1500);
                    elm("ATST64", 1500);
                    elm(ia, 1500);
                    elm(strcmp(ia, "ATIIA10") == 0 ? "ATSH8110F1" : "ATSH8111F1", 1500);
                    if (elm("0100", 9000) && strstr(resp_, "4100")) {
                        foundEcu = true;
                        has0100Mask = true;
                        isKline_ = true;
                        strlcpy(maskResp, resp_, sizeof maskResp);
                        break;
                    }
                    if (SerialBT.connected() && elm("010C", 3000) && strstr(resp_, "410C")) {
                        foundEcu = true;
                        has0100Mask = false;
                        isKline_ = true;
                        break;
                    }
                }
            }

            if (foundEcu) {
                // Detect if ATSP0 auto-selected an ISO/KWP K-Line protocol (3, 4, or 5)
                // (skipped in legacy A/B: v3.4 never ran ATDPN and isKline_ stays false without the ladder)
                if (!isKline_ && !LEGACY_SEARCH && elm("ATDPN", 1500)) {
                    size_t rl = strlen(resp_);
                    char pCh = rl ? resp_[rl - 1] : 0;
                    if (pCh == '3' || pCh == '4' || pCh == '5') {
                        isKline_ = true;
                        elm("ATKW0", 1500);
                        elm("ATST64", 1500);
                    }
                }
                // The 0100 reply says which PIDs 01-20 this ECU has; poll only those. Per-PID
                // "NO DATA" counts start fresh, so a sleepy ECU doesn't disable a PID for good.
                memset(pidMask_, 0, sizeof pidMask_);
                if (has0100Mask) {
                    pidMask_[0] = obdSupportedPids(maskResp);
                    // follow the chain: the last bit of each page says whether the next page exists
                    for (int pg = 1; pg < 5 && (pidMask_[pg - 1] & 1); pg++) {
                        char cmd[5];
                        snprintf(cmd, sizeof cmd, "01%02X", pg * 0x20);
                        if (!elm(cmd, 3500)) break;   // slow clones / K-Line answer later pages past 800 ms
                        pidMask_[pg] = obdSupportedPidsPage(resp_, pg * 0x20);
                    }
                }
                memset(noData_, 0, sizeof noData_);
                nodataRun_ = 0;
                // Engine was off/cranking when this mask was read -> mark it stale so S_RUN
                // re-reads 0100 once the engine actually runs (BMW IAT/oil blanking bug).
                maskStale_ = has0100Mask && lastRpm_ < 400.0f;
                engRunMs_ = 0;
                maskRerun_ = false;
                voltFromEcu_ = false;               // re-decide between 0142 and ATRV
                hvHeaderDirty_ = false;
                hvCurHeader_ = 0;
                hvLastProf_ = 0;
                hvAutoIdx_ = HV_PROF_TOY_G3;
                hvAutoFail_ = 0;
                hvStep_ = 0;
                hvCycleOk_ = false;
                hvState_ = HvBatteryState{};
                dpfCurHeader_ = 0;
                dpfLastProf_ = 0;
                dpfAutoIdx_ = DPF_PROF_RENAULT;
                dpfAutoFail_ = 0;
                dpfStep_ = 0;
                dpfCycleOk_ = false;
                dpfState_ = DpfState{};
                lastBgHvMs_ = 0;
                lastBgDpfMs_ = 0;
                lastBgAtfMs_ = 0;
                atfLocked_ = -1;
                atfProbe_ = 0;
                lastBgOilMs_ = 0;
                oil22Locked_ = -1;
                oil22Fails_ = 0;
                lastRpm_ = -1.0f;
                lastRpmMs_ = 0;
                crankTick_ = 0;
                Log.printf("[obd] ECU found (kline=%d), PIDs 01-A0: %08lX %08lX %08lX %08lX %08lX\n",
                           isKline_ ? 1 : 0,
                           (unsigned long)pidMask_[0], (unsigned long)pidMask_[1], (unsigned long)pidMask_[2],
                           (unsigned long)pidMask_[3], (unsigned long)pidMask_[4]);
                bus::setLink(Link::Live, "");
                errors_ = 0;
                // searchFails_ is NOT reset here: a phantom lock (010C-style answer,
                // then all NO DATA) must keep burning the counter toward ECU WEDGED.
                if (!isKline_) {
                    // Pin the protocol the 0100 just discovered so every later 41xx is served
                    // from cache — otherwise iCar Pro re-searches the bus each time (~10x slower).
                    if (!elm("AT DPF0", 3000) || !strstr(resp_, "OK"))
                        Log.printf("[obd] AT DPF0 not supported ('%s', %lu ms), protocol stays in auto-search\n",
                                   resp_, (unsigned long)lastReplyMs_);
                }
                // VIN Auto-Detect (Mode 09 PID 02) to route DPF/HV/ATF probes straight to the
                // matching OEM profile without cross-brand probing or slowing down startup.
                brand_ = BRAND_UNKNOWN;
                vin_[0] = 0;
                if (!isKline_ && !LEGACY_SEARCH) {
                    if (elm("0902", 1800) && obdParseVin(resp_, vin_)) {
                        brand_ = obdBrandFromVin(vin_);
                        Log.printf("[obd] VIN %s -> brand=%s\n", vin_, obdBrandName(brand_));
                    }
                    switch (brand_) {
                        case BRAND_VAG:     dpfAutoIdx_ = DPF_PROF_VAG_TDI; break;
                        case BRAND_MAZDA:   dpfAutoIdx_ = DPF_PROF_MAZDA;   break;
                        case BRAND_FORD:    dpfAutoIdx_ = DPF_PROF_FORD;    break;
                        case BRAND_OPEL:    dpfAutoIdx_ = DPF_PROF_OPEL;    break;
                        case BRAND_TOYOTA:  dpfAutoIdx_ = DPF_PROF_TOYOTA;  break;
                        case BRAND_RENAULT: dpfAutoIdx_ = DPF_PROF_RENAULT; break;
                        case BRAND_UNKNOWN: dpfAutoIdx_ = DPF_PROF_RENAULT; break;
                        default:            dpfAutoIdx_ = DPF_PROF_STD_OBD; break;
                    }
                    switch (brand_) {
                        case BRAND_TOYOTA:  hvAutoIdx_ = HV_PROF_TOY_G3;  break;
                        case BRAND_HYU_KIA: hvAutoIdx_ = HV_PROF_HYU_KIA; break;
                        case BRAND_UNKNOWN: hvAutoIdx_ = HV_PROF_TOY_G3;  break;
                        default:            hvAutoIdx_ = HV_PROF_STD_OBD; break;
                    }
                    if (brand_ == BRAND_MAZDA) atfProbe_ = 3;
                    else if (brand_ == BRAND_FORD) atfProbe_ = 4;
                    else if (brand_ == BRAND_VAG) atfProbe_ = 6;
                    else if (brand_ == BRAND_TOYOTA) atfProbe_ = 7;
                    else if (brand_ == BRAND_SUBARU) atfProbe_ = 9;
                    else if (brand_ == BRAND_MITSUBISHI) atfProbe_ = 10;
                    else if (brand_ == BRAND_HONDA) atfProbe_ = 12;
                    else atfProbe_ = 0;
                }
                state_ = S_RUN;
            } else {
                Log.printf("[obd] ECU search failed, last -> '%s' (%u bytes, %lu ms)\n",
                           resp_, lastBytes_, (unsigned long)lastReplyMs_);
                if (!SerialBT.connected()) {
                    retryIn(2000, S_CONNECT, "BT LOST");
                } else if (++searchFails_ >= 6 && !LEGACY_SEARCH) {
                    // BT is up but full ladder trips found nothing: the adapter is
                    // wedged mid-search and reset commands just get swallowed. Drop the SPP
                    // session (acts like a power-cycle) — wait 10 s before re-paging for
                    // single-client vGate/clone teardown.
                    searchFails_ = 0;
                    Log.println("[obd] ECU search wedged - dropping BT, 10 s before fresh session");
                    SerialBT.disconnect();
                    retryIn(10000, S_CONNECT, "ECU WEDGED");
                } else if (klineLadderRan && !LEGACY_SEARCH) {
                    // K-Line / ATFI ladder may have latched the adapter: abort, restore
                    // ATSP0, and run a full S_INIT before the next AUTO retry.
                    Log.println("[obd] K-Line ladder failed - ATSP0 + full re-init before AUTO retry");
                    elmAbortAndSync();
                    elm("ATSP0", 2000);
                    retryIn(3000, S_INIT, "NO ECU");
                } else if (canLadderRan && !LEGACY_SEARCH) {
                    // Safe CAN ladder missed: restore broadcast header and AUTO protocol.
                    Log.println("[obd] CAN ladder failed - restoring ATSH 7DF + ATSP0");
                    elmAbortAndSync();
                    elm("ATSH 7DF", 1000);
                    elm("ATSP0", 2000);
                    retryIn(3000, S_SEARCH, "NO ECU");
                } else {
                    // Pure AUTO rounds: plain retry without resetting the adapter.
                    retryIn(3000, S_SEARCH, "NO ECU");   // ignition off?
                }
            }
        }
        break;

    case S_RUN: {
#if defined(EDITH_SX4_BETA)
        if (sx4Can2100_) {
            pollSx4Can2100();
            break;
        }
#endif
        if (maskRerun_) {                   // cold-link mask fix (BMW blanking), once per link
            maskRerun_ = false;
            maskStale_ = false;
            engRunMs_ = 0;
            reMask();
        }
        // Never send 11-bit CAN headers (ATSH 7E0/7DF) on an active K-Line link,
        // otherwise ELM327 overwrites the 3-byte K-Line header and drops the ECU!
        if (!isKline_) {
            if (hvMode) {
                pollHv();
                break;
            }
            if (dpfMode) {
                pollDpf();
                break;
            }
            if (hvHeaderDirty_) {
                if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
                hvHeaderDirty_ = false;
                hvCurHeader_ = 0;
                dpfCurHeader_ = 0;
            }
            if (fastSpeed < 2) {
                uint32_t nowBg = millis();
                if (hvBg && (nowBg - lastBgHvMs_ >= 2500u)) {
                    pollHv();
                    if (hvHeaderDirty_) {
                        if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
                        hvHeaderDirty_ = false;
                        hvCurHeader_ = 0;
                    }
                    lastBgHvMs_ = millis();
                    break;
                }
                if (dpfBg && (nowBg - lastBgDpfMs_ >= 2500u)) {
                    pollDpf();
                    if (hvHeaderDirty_) {
                        if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
                        hvHeaderDirty_ = false;
                        dpfCurHeader_ = 0;
                    }
                    lastBgDpfMs_ = millis();
                    break;
                }
                if (atfBg && (nowBg - lastBgAtfMs_ >= 2500u)) {
                    pollAtf();
                    lastBgAtfMs_ = millis();
                    break;
                }
                if (noData_[P_OIL] >= 3 && oil22Locked_ != -2 &&
                    (brand_ == BRAND_FORD || brand_ == BRAND_MAZDA ||
                     brand_ == BRAND_VAG || brand_ == BRAND_RENAULT ||
                     brand_ == BRAND_UNKNOWN) &&
                    (nowBg - lastBgOilMs_ >= 3000u)) {
                    pollOil22();
                    lastBgOilMs_ = millis();
                    break;
                }
                // Re-enabled in v3.11 after real-car verification on BMW X1 U11 (ELM327 v1.5):
                // ATAR + ATCEA + ATCRA + ATSH 7DF restores all 3 ECUs (7E8/7E9/7EC) cleanly.
                if (brand_ == BRAND_BMW && bmwGearState_ >= 0 &&
                    (nowBg - lastBmwGearMs_ >= 600u)) {
                    pollBmwGear();
                    lastBmwGearMs_ = millis();
                    break;
                }
            }
        }
        // Adaptive 3-mode poll scheduler:
        //  1) Crank-Watch (RPM < 450 & fresh): fast alternate RPM <-> Voltage (~4-8 Hz) for Min Crank Voltage
        //  2) Drag-Burst  (fastSpeed >= 2):     67% SPEED + 33% RPM for 0-100 km/h precision
        //  3) Normal / Drag-Idle:               6-request drive cycle (RPM 33-50%, TPS 17%, SPEED 17-33%, HOT, REST)
        int idx = -1;
        const bool crankWatch = (lastRpm_ >= 0.0f && lastRpm_ < 450.0f && (millis() - lastRpmMs_) < 3000u);
        if (crankWatch) {
            const uint8_t ct = crankTick_++;
            if ((ct % 12) == 11) {
                idx = nextUsable(kRest, sizeof kRest, restSlot_);
            } else if ((ct & 1) == 0) {
                idx = P_RPM;
            } else {
                if (noData_[P_VOLT] < 3) idx = P_VOLT;
                else if (usable(P_VOLT_MODULE)) idx = P_VOLT_MODULE;
                else idx = P_RPM;
            }
        } else if (fastSpeed >= 2 && usable(P_SPEED)) {
            const uint8_t tick = (uint8_t)(tick_++ % kCycleLen);
            idx = (tick == 1 || tick == 4) ? P_RPM : P_SPEED;
        } else {
            const uint8_t tick = (uint8_t)(tick_++ % kCycleLen);
#if defined(EDITH_CSV_LOG)
            // Optional fast 4-PID priority cycle (RPM, TPS, MAF, Lambda/O2)
            if (tick == 0 || tick == 4) {                       // 0, 4 -> RPM (33%)
                idx = P_RPM;
            } else if (tick == 1) {                             // 1 -> TPS (17%)
                idx = usable(P_TPS) ? P_TPS : P_RPM;
            } else if (tick == 2) {                             // 2 -> MAF (17%)
                idx = usable(P_MAF) ? P_MAF : nextUsable(kHot, sizeof kHot, hotSlot_);
            } else if (tick == 3) {                             // 3 -> LAMBDA / O2 V1 (17%)
                if (usable(P_LAMBDA1)) idx = P_LAMBDA1;
                else if (usable(P_O2_V1)) idx = P_O2_V1;
                else idx = P_RPM;
            } else {                                            // 5 -> REST (keep ECT/Volt/Spd fresh)
                idx = nextUsable(kRest, sizeof kRest, restSlot_);
            }
#else
            if (tick == 0 || tick == 3) {                       // 0, 3 -> RPM (33%)
                idx = P_RPM;
            } else if (tick == 1) {                             // 1 -> TPS (17%)
                idx = usable(P_TPS) ? P_TPS : nextUsable(kHot, sizeof kHot, hotSlot_);
            } else if (tick == 2) {                             // 2 -> SPEED (17%)
                idx = usable(P_SPEED) ? P_SPEED : nextUsable(kHot, sizeof kHot, hotSlot_);
            } else if (tick == 4) {                             // 4 -> Drag-Idle SPEED or HOT(MAP/LOAD)
                if (fastSpeed && usable(P_SPEED)) idx = P_SPEED;
                else idx = nextUsable(kHot, sizeof kHot, hotSlot_);
            } else {                                            // 5 -> REST (17%)
                idx = nextUsable(kRest, sizeof kRest, restSlot_);
            }
#endif
        }
        if (idx < 0) idx = nextUsable(kHot, sizeof kHot, hotSlot_);
        if (idx < 0) idx = nextUsable(kRest, sizeof kRest, restSlot_);
        if (idx < 0 && fastSpeed) idx = P_SPEED;
        if (idx < 0) idx = P_RPM;
        const uint32_t tReq = micros();
        if (wlog::active()) wlog::setRadioBusy(true);  // BT resident on the shared radio: keep WiFi from starving it
        // This used to alternate: every second call threw the scheduled PID away and read SPEED
        // again, "to hold the BT link alive". There is no idle to keep awake — a request leaves
        // for the adapter every ~110 ms — and the cost was half the bus spent on a duplicate
        // reading: the hot tier landed at 2 s (the rider's "TPS follows the foot late"), the rest
        // sweep at ~15 s (the cells blinking "--"), and those calls never reached busTiming, so
        // the "[obd] bus" line reported the good half only and the schedule looked 2x better
        // than the screen was.
        if (nodataRun_ == 24 && !isKline_) elm("ATSH 7DF", 1000);
        if (nodataRun_ == 12 || nodataRun_ == 24) idx = P_RPM; // probe live RPM before declaring NO ECU
        bool answered = readPid(idx);
        busTiming(tReq);
        if (answered && nodataRun_ < 36) {
            errors_ = 0;
            bus::setLink(Link::Live, "");
        } else if (nodataRun_ >= 36) {                     // ECU answers nothing but NO DATA for ~4-5s
            Log.println("[obd] only NO DATA replies, searching for the ECU again");
            if (SerialBT.connected() && !LEGACY_SEARCH && ++searchFails_ >= 3) {
                // Phantom lock: the adapter answers AT but nothing real lives on the
                // bus, and re-searching it forever never heals it. Same fresh-SPP
                // recovery as a wedged mid-search.
                searchFails_ = 0;
                Log.println("[obd] phantom lock x3 - dropping BT, 10 s before fresh session");
                SerialBT.disconnect();
                retryIn(10000, S_CONNECT, "ECU WEDGED");
            } else {
                elmAbortAndSync();
                if (!isKline_) elm("ATSP0", 2000);
                retryIn(2000, S_SEARCH, "NO ECU");
            }
        } else if (++errors_ >= 8) {                       // tolerate transient bad/0xFF frames before reconnect
            Log.printf("[obd] lost ECU, last reply '%s'\n", resp_);
            if (!SerialBT.connected()) retryIn(500, S_CONNECT, "BT LOST");
            else retryIn(1000, S_SEARCH, "ECU LOST");
        }
        break;
    }
    }
}

// ---- DTC (Diagnostic Trouble Codes) -------------------------------------------
int ObdSource::readDTC(char dtcCodes[][8], int maxCodes) {
    if (!btStarted_ || state_ != S_RUN) return 0;
    if (!elm("03", 5000)) return 0;
    return obdParseDTC(resp_, dtcCodes, maxCodes);
}

bool ObdSource::clearDTC() {
    if (!btStarted_ || state_ != S_RUN) return false;
    if (!elm("04", 5000)) return false;
    return obdClearDTC_OK(resp_);
}

void ObdSource::pollHv() {
    const uint8_t reqProf = hvProfile;
    const uint8_t prof = (reqProf == HV_PROF_AUTO) ? hvAutoIdx_ : reqProf;

    if (hvCurHeader_ != prof) {
        const char *hdr = "ATSH 7DF";
        bool dirty = false;
        if (prof == HV_PROF_TOY_G3) { hdr = "ATSH 7E2"; dirty = true; }
        else if (prof == HV_PROF_TOY_TNGA) { hdr = "ATSH 747"; dirty = true; }
        else if (prof == HV_PROF_TOY_G2) { hdr = "ATSH 7E3"; dirty = true; }
        else if (prof == HV_PROF_HYU_KIA) { hdr = "ATSH 7E4"; dirty = true; }
        elm(hdr, 1000);
        hvCurHeader_ = prof;
        hvHeaderDirty_ = dirty;
    }
    if (hvLastProf_ != prof) {
        hvLastProf_ = prof;
        hvStep_ = 0;
        hvCycleOk_ = false;
        hvState_ = HvBatteryState{};
    }

    auto recomputeBlocks = [&]() {
        if (hvState_.blockCount == 0) return;
        float mn = 999.0f, mx = 0.0f, sum = 0.0f;
        uint8_t mnI = 1, mxI = 1;
        for (uint8_t i = 0; i < hvState_.blockCount; i++) {
            float bv = hvState_.blockV[i];
            sum += bv;
            if (bv < mn) { mn = bv; mnI = (uint8_t)(i + 1); }
            if (bv > mx) { mx = bv; mxI = (uint8_t)(i + 1); }
        }
        hvState_.hasBlocks = true;
        hvState_.minV = mn;
        hvState_.maxV = mx;
        hvState_.deltaV = mx - mn;
        hvState_.minIdx = mnI;
        hvState_.maxIdx = mxI;
        if (hvState_.blockCount >= 12) {
            hvState_.packV = sum;
            hvState_.hasPack = true;
            hvState_.packKw = hvState_.packV * hvState_.packA / 1000.0f;
        }
    };

    bool stepOk = false;
    bool oemHvOk = false;
    uint8_t stepCount = 1;

    if (prof == HV_PROF_TOY_G3) {
        stepCount = 4;
        uint8_t st = hvStep_ % stepCount;
        if (st == 0 && elm("2181", 1500)) {
            uint8_t cnt = 0;
            if (obdParseToyG3Blocks(resp_, hvState_.blockV, cnt) == OBD_OK) {
                hvState_.blockCount = cnt;
                recomputeBlocks();
                stepOk = true;
                oemHvOk = true;
            }
        } else if (st == 1 && elm("2187", 1500)) {
            uint8_t cnt = 0;
            if (obdParseToyG3Temps(resp_, hvState_.tempC, cnt) == OBD_OK) {
                hvState_.tempCount = cnt;
                hvState_.hasTemp = true;
                float mx = -99.0f;
                for (uint8_t i = 0; i < cnt; i++) if (hvState_.tempC[i] > mx) mx = hvState_.tempC[i];
                hvState_.tempMax = mx;
                stepOk = true;
                oemHvOk = true;
            }
        } else if (st == 2 && elm("2198", 1500)) {
            float amps = 0.0f;
            if (obdParseToyG3Current(resp_, amps) == OBD_OK) {
                hvState_.packA = amps;
                if (hvState_.hasPack) hvState_.packKw = hvState_.packV * amps / 1000.0f;
                bus::publish(CH_HV_KW, hvState_.packKw);
                stepOk = true;
                oemHvOk = true;
            }
        } else if (st == 3) {
            float soc = 0.0f;
            static const char *const kSocCmds[4] = { "21C3", "22005B", "227A76", "015B" };
            for (const char *sc : kSocCmds) {
                if (elm(sc, 1500) && obdParseToyG3Soc(resp_, soc) == OBD_OK) {
                    hvState_.soc = soc;
                    hvState_.hasSoc = true;
                    bus::publish(CH_HV_SOC, soc);
                    stepOk = true;
                    if (strcmp(sc, "015B") != 0) oemHvOk = true;
                    break;
                }
            }
        }
    } else if (prof == HV_PROF_TOY_TNGA) {
        // Toyota/Lexus TNGA / Gen 4-5 Hybrid BMS (ATSH 747)
        stepCount = 4;
        uint8_t st = hvStep_ % stepCount;
        if (st == 0 && elm("2181", 1500)) {
            uint8_t cnt = 0;
            if (obdParseToyG3Blocks(resp_, hvState_.blockV, cnt) == OBD_OK) {
                hvState_.blockCount = cnt;
                recomputeBlocks();
                stepOk = true;
                oemHvOk = true;
            }
        } else if (st == 1) {
            uint8_t cnt = 0;
            static const char *const kTempCmds[3] = { "2187", "21D4", "2200D3" };
            for (const char *tc : kTempCmds) {
                if (elm(tc, 1500) && obdParseToyG3Temps(resp_, hvState_.tempC, cnt) == OBD_OK) {
                    hvState_.tempCount = cnt;
                    hvState_.hasTemp = true;
                    float mx = -99.0f;
                    for (uint8_t i = 0; i < cnt; i++) if (hvState_.tempC[i] > mx) mx = hvState_.tempC[i];
                    hvState_.tempMax = mx;
                    stepOk = true;
                    oemHvOk = true;
                    break;
                }
            }
        } else if (st == 2 && elm("2198", 1500)) {
            float amps = 0.0f;
            if (obdParseToyG3Current(resp_, amps) == OBD_OK) {
                hvState_.packA = amps;
                if (hvState_.hasPack) hvState_.packKw = hvState_.packV * amps / 1000.0f;
                bus::publish(CH_HV_KW, hvState_.packKw);
                stepOk = true;
                oemHvOk = true;
            }
        } else if (st == 3) {
            float soc = 0.0f;
            static const char *const kSocCmds[4] = { "22005B", "227A76", "21C3", "015B" };
            for (const char *sc : kSocCmds) {
                if (elm(sc, 1500) && obdParseToyG3Soc(resp_, soc) == OBD_OK) {
                    hvState_.soc = soc;
                    hvState_.hasSoc = true;
                    bus::publish(CH_HV_SOC, soc);
                    stepOk = true;
                    if (strcmp(sc, "015B") != 0) oemHvOk = true;
                    break;
                }
            }
        }
    } else if (prof == HV_PROF_TOY_G2) {
        stepCount = 3;
        uint8_t st = hvStep_ % stepCount;
        if (st == 0 && elm("21CE", 1500)) {
            float soc = 0.0f, amps = 0.0f;
            uint8_t cnt = 0;
            if (obdParseToyG2Ce(resp_, soc, amps, hvState_.blockV, cnt) == OBD_OK) {
                hvState_.soc = soc;
                hvState_.hasSoc = true;
                hvState_.packA = amps;
                if (cnt > 0) {
                    hvState_.blockCount = cnt;
                    recomputeBlocks();
                }
                bus::publish(CH_HV_SOC, soc);
                stepOk = true;
            }
        } else if (st == 1 && elm("21CF", 1500)) {
            uint8_t cnt = 0;
            int8_t fan = -1;
            if (obdParseToyG2Cf(resp_, hvState_.tempC, cnt, fan) == OBD_OK) {
                hvState_.tempCount = cnt;
                hvState_.hasTemp = (cnt > 0);
                hvState_.fanLvl = fan;
                float mx = -99.0f;
                for (uint8_t i = 0; i < cnt; i++) if (hvState_.tempC[i] > mx) mx = hvState_.tempC[i];
                if (cnt > 0) hvState_.tempMax = mx;
                stepOk = true;
            }
        } else if (st == 2 && elm("21D0", 1500)) {
            float mn = 0.0f, mx = 0.0f;
            if (obdParseToyG2D0(resp_, mn, mx) == OBD_OK) {
                hvState_.hasBlocks = true;
                hvState_.minV = mn;
                hvState_.maxV = mx;
                hvState_.deltaV = mx - mn;
                if (!hvState_.hasPack) {
                    hvState_.packV = ((mn + mx) * 0.5f) * 14.0f;
                    hvState_.hasPack = true;
                }
                hvState_.packKw = hvState_.packV * hvState_.packA / 1000.0f;
                bus::publish(CH_HV_KW, hvState_.packKw);
                stepOk = true;
            }
        }
    } else if (prof == HV_PROF_HYU_KIA) {
        stepCount = 1;
        if (elm("220101", 1800)) {
            float soc = 0.0f, pv = 0.0f, pa = 0.0f, mn = 0.0f, mx = 0.0f, tm = 0.0f;
            uint8_t mnI = 0, mxI = 0;
            if (obdParseHyuKia220101(resp_, soc, pv, pa, mn, mnI, mx, mxI, tm) == OBD_OK) {
                hvState_.soc = soc;
                hvState_.hasSoc = true;
                hvState_.packV = pv;
                hvState_.packA = pa;
                hvState_.packKw = pv * pa / 1000.0f;
                hvState_.hasPack = true;
                hvState_.minV = mn;
                hvState_.maxV = mx;
                hvState_.deltaV = mx - mn;
                hvState_.minIdx = mnI;
                hvState_.maxIdx = mxI;
                hvState_.hasBlocks = true;
                hvState_.tempC[0] = tm;
                hvState_.tempCount = 1;
                hvState_.tempMax = tm;
                hvState_.hasTemp = true;
                bus::publish(CH_HV_SOC, soc);
                bus::publish(CH_HV_KW, hvState_.packKw);
                stepOk = true;
            }
        }
    } else {
        stepCount = 2;
        uint8_t st = hvStep_ % stepCount;
        if (st == 0 && elm("015B", 1500)) {
            float soc = 0.0f;
            if (obdParsePid(resp_, 0x5B, soc) == OBD_OK) {
                hvState_.soc = soc;
                hvState_.hasSoc = true;
                bus::publish(CH_HV_SOC, soc);
                stepOk = true;
            }
        } else if (st == 1 && elm("019A", 1500)) {
            float pv = 0.0f, pa = 0.0f;
            if (obdParseHybrid(resp_, pv, pa) == OBD_OK) {
                hvState_.packV = pv;
                hvState_.packA = pa;
                hvState_.packKw = pv * pa / 1000.0f;
                hvState_.hasPack = true;
                bus::publish(CH_HV_KW, hvState_.packKw);
                stepOk = true;
            }
        }
    }

    if (stepOk) {
        // In AUTO mode, only lock Toyota 7E2/747 profiles when an OEM Mode 21/22 reply succeeded
        // (prevents generic Mode 01 015B fallback on 7E2 from blocking TNGA 747 detection).
        const bool isToyOem = (prof == HV_PROF_TOY_G3 || prof == HV_PROF_TOY_TNGA);
        if (reqProf != HV_PROF_AUTO || !isToyOem || oemHvOk) {
            hvCycleOk_ = true;
            hvAutoFail_ = 0;
        }
        hvState_.activeProf = prof;
        nodataRun_ = 0;
        errors_ = 0;
        bus::setLink(Link::Live, "");
    } else if (!SerialBT.connected()) {
        retryIn(500, S_CONNECT, "BT LOST");
        return;
    }

    hvStep_++;
    if ((hvStep_ % stepCount) == 0) {
        if (!hvCycleOk_ && reqProf == HV_PROF_AUTO) {
            if (++hvAutoFail_ >= 2) {
                hvAutoFail_ = 0;
                hvAutoIdx_++;
                if (hvAutoIdx_ == HV_PROF_TOY_TNGA && brand_ != BRAND_TOYOTA && brand_ != BRAND_UNKNOWN) {
                    hvAutoIdx_++;
                }
                if (hvAutoIdx_ >= HV_PROF_COUNT) hvAutoIdx_ = HV_PROF_TOY_G3;
            }
        }
        hvCycleOk_ = false;
    }

    bus::publishHv(hvState_);
    delay(40);
}

void ObdSource::pollDpf() {
#ifdef EDITH_BMW_SCAN_TEST
    if (dpfMode) {
        static const char *const kBmwCmds[DpfState::BMW_SCAN_N] = {
            "22F45C", "22582C", "22582D", "225812",
            "225830", "224200", "224201", "224405",
            "22D100", "22D101", "22F47A", "22F47C"
        };
        uint8_t st = dpfStep_ % DpfState::BMW_SCAN_N;
        if (elm("ATSH 6F1", 1000)) {
            elm("ATCEA 12", 800);
            elm("ATCRA 612", 800);
            elm("ATFC SH 6F1", 800);
            elm("ATFC SD 12 30 00 00", 800);
            elm("ATFC SM 1", 800);
            if (elm(kBmwCmds[st], 1500)) {
                size_t len = strlen(resp_);
                if (len > 17) len = 17;
                memcpy(dpfState_.bmwRaw[st], resp_, len);
                dpfState_.bmwRaw[st][len] = 0;
                if (strstr(resp_, "62")) dpfState_.bmwHitMask |= (uint16_t)(1u << st);
                Log.printf("[bmw6f1] %s -> %s\n", kBmwCmds[st], dpfState_.bmwRaw[st]);
                nodataRun_ = 0;
                errors_ = 0;
                bus::setLink(Link::Live, "");
            } else {
                strlcpy(dpfState_.bmwRaw[st], "TIMEOUT", sizeof dpfState_.bmwRaw[st]);
                if (!SerialBT.connected()) {
                    retryIn(500, S_CONNECT, "BT LOST");
                    return;
                }
            }
            elm("ATCEA", 800);
            elm("ATCRA", 800);
            elm("ATFC SM 0", 800);
            elm("ATSH 7DF", 800);
        }
        dpfCurHeader_ = 0;
        hvHeaderDirty_ = false;
        dpfStep_++;
        dpfState_.activeProf = DPF_PROF_STD_OBD;
        bus::publishDpf(dpfState_);
        delay(40);
        return;
    }
#endif
    const uint8_t reqProf = dpfProfile;
    const uint8_t prof = (reqProf == DPF_PROF_AUTO) ? dpfAutoIdx_ : reqProf;

    if (dpfCurHeader_ != prof) {
        const char *hdr = "ATSH 7DF";
        bool dirty = false;
        if (prof == DPF_PROF_RENAULT || prof == DPF_PROF_VAG_TDI || prof == DPF_PROF_MAZDA || prof == DPF_PROF_FORD || prof == DPF_PROF_OPEL || prof == DPF_PROF_TOYOTA) { hdr = "ATSH 7E0"; dirty = true; }
        elm(hdr, 1000);
        if (prof == DPF_PROF_VAG_TDI) {
            // Open UDS Extended Diagnostic Session for VAG PCR2.1 / EDC17 DPF DIDs (safe if ignored)
            elm("1003", 800);
        }
        dpfCurHeader_ = prof;
        hvHeaderDirty_ = dirty;
    }
    if (dpfLastProf_ != prof) {
        dpfLastProf_ = prof;
        dpfStep_ = 0;
        dpfCycleOk_ = false;
        dpfState_ = DpfState{};
    }

    bool stepOk = false;
    bool oemUdsOk = false;
    uint8_t stepCount = 2;

    if (prof == DPF_PROF_RENAULT) {
        stepCount = 4;
        uint8_t st = dpfStep_ % stepCount;
        uint16_t raw = 0;
        if (st == 0 && elm("22242C", 1500) && obdParseUds16(resp_, "62242C", raw) == OBD_OK) {
            float g = raw / 100.0f;
            if (g <= 150.0f) {
                dpfState_.sootG = g;
                dpfState_.sootPct = (g / 35.0f) * 100.0f;
                if (dpfState_.sootPct > 100.0f) dpfState_.sootPct = 100.0f;
                dpfState_.hasSoot = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 1) {
            if (elm("222542", 1500) && obdParseUds16(resp_, "622542", raw) == OBD_OK && raw <= 1500) {
                dpfState_.diffMbar = (float)raw;
                dpfState_.hasDiffP = true;
                stepOk = true;
                oemUdsOk = true;
            } else if (elm("017A", 1200)) {
                float mb = 0.0f;
                if (obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                    dpfState_.diffMbar = mb;
                    dpfState_.hasDiffP = true;
                    stepOk = true;
                }
            }
        } else if (st == 2) {
            if (elm("222441", 1500) && obdParseUds16(resp_, "622441", raw) == OBD_OK) {
                float t = ((float)raw - 2730.0f) / 10.0f;
                if (t >= -40.0f && t <= 1000.0f) {
                    dpfState_.tempC = t;
                    dpfState_.hasTemp = true;
                    if (t >= 520.0f) dpfState_.regenActive = true;
                    stepOk = true;
                    oemUdsOk = true;
                }
            } else if (elm("017C", 1200)) {
                float t = 0.0f;
                if (obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                    dpfState_.tempC = t;
                    dpfState_.hasTemp = true;
                    if (t >= 520.0f) dpfState_.regenActive = true;
                    stepOk = true;
                }
            }
        } else if (st == 3 && elm("222056", 1500)) {
            bool act = false;
            if (obdParseRenRegen(resp_, act) == OBD_OK) {
                dpfState_.regenActive = act || (dpfState_.hasTemp && dpfState_.tempC >= 520.0f);
                stepOk = true;
                oemUdsOk = true;
            }
        }
    } else if (prof == DPF_PROF_VAG_TDI) {
        stepCount = 4;
        uint8_t st = dpfStep_ % stepCount;
        uint16_t raw = 0;
        if (st == 0) {
            // Soot mass calculated: EDC17 (22114F), PCR2.1 (2220F2), or EA288/MD1 (22208B)
            bool got = (elm("22114F", 1500) && obdParseUds16(resp_, "62114F", raw) == OBD_OK);
            if (!got) got = (elm("2220F2", 1500) && obdParseUds16(resp_, "6220F2", raw) == OBD_OK);
            if (!got) got = (elm("22208B", 1500) && obdParseUds16(resp_, "62208B", raw) == OBD_OK);
            if (got) {
                float g = raw / 100.0f;
                if (g <= 150.0f) {
                    dpfState_.sootG = g;
                    dpfState_.sootPct = (g / 24.0f) * 100.0f;
                    if (dpfState_.sootPct > 100.0f) dpfState_.sootPct = 100.0f;
                    dpfState_.hasSoot = true;
                    stepOk = true;
                    oemUdsOk = true;
                }
            }
        } else if (st == 1) {
            // Soot mass measured: EDC17 (22114E), PCR2.1 (2220F3), or EA288/MD1 (22208C)
            bool got = (elm("22114E", 1500) && obdParseUds16(resp_, "62114E", raw) == OBD_OK);
            if (!got) got = (elm("2220F3", 1500) && obdParseUds16(resp_, "6220F3", raw) == OBD_OK);
            if (!got) got = (elm("22208C", 1500) && obdParseUds16(resp_, "62208C", raw) == OBD_OK);
            if (got) {
                float g = raw / 100.0f;
                if (g <= 150.0f) {
                    dpfState_.sootMeasG = g;
                    dpfState_.hasMeas = true;
                    stepOk = true;
                    oemUdsOk = true;
                }
            }
        } else if (st == 2) {
            // Distance since last regen: EDC17 (221156), PCR2.1 (2220F5), or EA288/MD1 (22208D)
            float km = 0.0f;
            if (elm("221156", 1500) && obdParseVagDistKm(resp_, km) == OBD_OK) {
                dpfState_.distKm = km;
                dpfState_.hasDist = true;
                stepOk = true;
                oemUdsOk = true;
            } else if (elm("2220F5", 1500) && obdParseUds16(resp_, "6220F5", raw) == OBD_OK) {
                dpfState_.distKm = (float)raw;
                dpfState_.hasDist = true;
                stepOk = true;
                oemUdsOk = true;
            } else if (elm("22208D", 1500) && obdParseVagDistKm(resp_, km) == OBD_OK) {
                dpfState_.distKm = km;
                dpfState_.hasDist = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 3) {
            // Differential pressure: Mode 01 7A, then VAG UDS (2214F9, 221152, PCR2.1 2220EA)
            bool gotP = false;
            if (elm("017A", 1200)) {
                float mb = 0.0f;
                if (obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                    dpfState_.diffMbar = mb;
                    dpfState_.hasDiffP = true;
                    gotP = true;
                    stepOk = true;
                }
            }
            if (!gotP) {
                const char *pCmds[3] = { "2214F9", "221152", "2220EA" };
                const char *pTags[3] = { "6214F9", "621152", "6220EA" };
                for (int k = 0; k < 3 && !gotP; k++) {
                    if (elm(pCmds[k], 1200) && obdParseUds16(resp_, pTags[k], raw) == OBD_OK) {
                        int16_t sraw = (int16_t)raw;
                        float mb = (sraw < 0) ? 0.0f : (float)sraw;
                        if (mb <= 1500.0f) {
                            dpfState_.diffMbar = mb;
                            dpfState_.hasDiffP = true;
                            gotP = true;
                            stepOk = true;
                            oemUdsOk = true;
                        }
                    }
                }
            }
            bool gotT = false;
            if (elm("017C", 1200)) {
                float t = 0.0f;
                if (obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                    dpfState_.tempC = t;
                    dpfState_.hasTemp = true;
                    dpfState_.regenActive = (t >= 520.0f);
                    gotT = true;
                    stepOk = true;
                }
            }
            if (!gotT && elm("2220E2", 1200) && obdParseUds16(resp_, "6220E2", raw) == OBD_OK) {
                float t = ((float)raw * 0.1f) - 273.15f;
                if (t >= -40.0f && t <= 1000.0f) {
                    dpfState_.tempC = t;
                    dpfState_.hasTemp = true;
                    dpfState_.regenActive = (t >= 520.0f);
                    stepOk = true;
                    oemUdsOk = true;
                }
            }
        }
    } else if (prof == DPF_PROF_MAZDA) {
        // Mazda Skyactiv-D (1.5D / 2.2D) PCM 7E0 UDS + Mode 01 DPF
        stepCount = 4;
        uint8_t st = dpfStep_ % stepCount;
        uint16_t raw = 0;
        if (st == 0 && elm("22042C", 1500) && obdParseUds16(resp_, "62042C", raw) == OBD_OK) {
            float g = raw / 628.0f; // PM_ACC g/L (regen typically ~6.0 g/L)
            if (g <= 100.0f) {
                dpfState_.sootG = g;
                dpfState_.sootPct = (g / 6.0f) * 100.0f;
                if (dpfState_.sootPct > 100.0f) dpfState_.sootPct = 100.0f;
                dpfState_.hasSoot = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 1 && elm("22042D", 1500) && obdParseUds16(resp_, "62042D", raw) == OBD_OK) {
            float g = raw / 628.0f; // PM_GEN g/L
            if (g <= 100.0f) {
                dpfState_.sootMeasG = g;
                dpfState_.hasMeas = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 2) {
            float mb = 0.0f;
            if (elm("017A", 1200) && obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            } else if (elm("22F47A", 1200) && obdParseDpfUdsDiffP(resp_, "62F47A", mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 3) {
            float t = 0.0f;
            if (elm("017C", 1200) && obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                if (t >= 520.0f) dpfState_.regenActive = true;
                stepOk = true;
            }
            bool act = false;
            if (elm("220380", 1200) && obdParseMazdaRegen(resp_, act) == OBD_OK) {
                dpfState_.regenActive = act || (dpfState_.hasTemp && dpfState_.tempC >= 520.0f);
                stepOk = true;
                oemUdsOk = true;
            }
        }
    } else if (prof == DPF_PROF_FORD) {
        // Ford Europe TDCi / EcoBlue / Ranger PCM 7E0 UDS + Mode 01 DPF
        stepCount = 3;
        uint8_t st = dpfStep_ % stepCount;
        if (st == 0) {
            float pct = 0.0f;
            bool got = (elm("22057B", 1500) && obdParseFordSootPct(resp_, "62057B", pct) == OBD_OK);
            if (!got) got = (elm("22042C", 1500) && obdParseFordSootPct(resp_, "62042C", pct) == OBD_OK);
            if (got) {
                dpfState_.sootPct = pct;
                dpfState_.sootG = pct * 0.35f;
                dpfState_.hasSoot = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 1) {
            float mb = 0.0f;
            if (elm("017A", 1200) && obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            } else if (elm("22F47A", 1200) && obdParseDpfUdsDiffP(resp_, "62F47A", mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 2) {
            float t = 0.0f;
            if (elm("017C", 1200) && obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = (t >= 520.0f);
                stepOk = true;
            } else if (elm("22F47C", 1200) && obdParseDpfUdsTemp(resp_, "62F47C", t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = (t >= 520.0f);
                stepOk = true;
                oemUdsOk = true;
            }
        }
    } else if (prof == DPF_PROF_OPEL) {
        // Opel / Vauxhall / GM CDTi PCM 7E0 UDS + Mode 01 DPF
        stepCount = 3;
        uint8_t st = dpfStep_ % stepCount;
        if (st == 0) {
            float pct = 0.0f;
            bool got = (elm("223275", 1500) && obdParseOpelSootPct(resp_, "623275", pct) == OBD_OK);
            if (!got) got = (elm("22336A", 1500) && obdParseOpelSootPct(resp_, "62336A", pct) == OBD_OK);
            if (got) {
                dpfState_.sootPct = pct;
                dpfState_.sootG = pct * 0.35f;
                dpfState_.hasSoot = true;
                stepOk = true;
                oemUdsOk = true;
            }
        } else if (st == 1) {
            bool act = false;
            if (elm("223274", 1200) && obdParseOpelRegen(resp_, act) == OBD_OK) {
                dpfState_.regenActive = act || (dpfState_.hasTemp && dpfState_.tempC >= 520.0f);
                stepOk = true;
                oemUdsOk = true;
            }
            float mb = 0.0f;
            if (elm("017A", 1200) && obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            } else if (elm("22F47A", 1200) && obdParseDpfUdsDiffP(resp_, "62F47A", mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            }
        } else if (st == 2) {
            float t = 0.0f;
            if (elm("017C", 1200) && obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = dpfState_.regenActive || (t >= 520.0f);
                stepOk = true;
            } else if (elm("22F47C", 1200) && obdParseDpfUdsTemp(resp_, "62F47C", t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = dpfState_.regenActive || (t >= 520.0f);
                stepOk = true;
            }
        }
    } else if (prof == DPF_PROF_TOYOTA) {
        // Toyota D-4D / 1GD / 2GD PCM 7E0 UDS + Mode 01 DPF (Yaris 1.4 D-4D, Hilux Revo, Fortuner)
        stepCount = 3;
        uint8_t st = dpfStep_ % stepCount;
        if (st == 0) {
            uint8_t raw = 0;
            if (elm("22114D", 1500)) {
                const char *p = strstr(resp_, "62114D");
                if (p && strlen(p + 6) >= 2) {
                    int a = obdHexByte(p + 6);
                    if (a >= 0 && a <= 100) {
                        raw = (uint8_t)a;
                        dpfState_.sootPct = (float)raw;
                        dpfState_.sootG = (float)raw * 0.35f;
                        dpfState_.hasSoot = true;
                        stepOk = true;
                        oemUdsOk = true;
                    }
                }
            }
        } else if (st == 1) {
            if (elm("22125B", 1200)) {
                const char *p = strstr(resp_, "62125B");
                if (p && strlen(p + 6) >= 2) {
                    int a = obdHexByte(p + 6);
                    if (a == 0xFF || a == 0x01 || a == 0x00) {
                        bool act = (a == 0xFF || a == 0x01);
                        dpfState_.regenActive = act || (dpfState_.hasTemp && dpfState_.tempC >= 520.0f);
                        stepOk = true;
                        oemUdsOk = true;
                    }
                }
            }
            float mb = 0.0f;
            if (elm("017A", 1200) && obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            } else if (elm("22F47A", 1200) && obdParseDpfUdsDiffP(resp_, "62F47A", mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            }
        } else if (st == 2) {
            float t = 0.0f;
            if (elm("017C", 1200) && obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = dpfState_.regenActive || (t >= 520.0f);
                stepOk = true;
            } else if (elm("22F47C", 1200) && obdParseDpfUdsTemp(resp_, "62F47C", t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = dpfState_.regenActive || (t >= 520.0f);
                stepOk = true;
            }
        }
    } else {
        // Generic Euro 5/6 (covers PSA BlueHDi / Opel / BMW / others via Mode 01 + ISO 14229 mirror)
        stepCount = 2;
        uint8_t st = dpfStep_ % stepCount;
        if (st == 0) {
            float mb = 0.0f;
            if (elm("017A", 1500) && obdParseDpfStdDiffP(resp_, mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            } else if (elm("22F47A", 1200) && obdParseDpfUdsDiffP(resp_, "62F47A", mb) == OBD_OK) {
                dpfState_.diffMbar = mb;
                dpfState_.hasDiffP = true;
                stepOk = true;
            }
        } else if (st == 1) {
            float t = 0.0f;
            if (elm("017C", 1500) && obdParseDpfStdTemp(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = (t >= 520.0f);
                stepOk = true;
            } else if (elm("22F47C", 1200) && obdParseDpfUdsTemp(resp_, "62F47C", t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = (t >= 520.0f);
                stepOk = true;
            } else if (elm("0178", 1500) && obdParseDpfStdEgt78(resp_, t) == OBD_OK) {
                dpfState_.tempC = t;
                dpfState_.hasTemp = true;
                dpfState_.regenActive = (t >= 520.0f);
                stepOk = true;
            }
        }
    }

    if (stepOk) {
        // In AUTO mode, only lock OEM profiles when their own UDS DIDs actually reply
        // (prevents Mode 01 017A/017C from blocking the matching brand profile).
        if (reqProf != DPF_PROF_AUTO || prof == DPF_PROF_STD_OBD || oemUdsOk) {
            dpfCycleOk_ = true;
            dpfAutoFail_ = 0;
        }
        dpfState_.activeProf = prof;
        nodataRun_ = 0;
        errors_ = 0;
        bus::setLink(Link::Live, "");
    } else if (!SerialBT.connected()) {
        retryIn(500, S_CONNECT, "BT LOST");
        return;
    }

    dpfStep_++;
    if ((dpfStep_ % stepCount) == 0) {
        if (!dpfCycleOk_ && reqProf == DPF_PROF_AUTO) {
            if (++dpfAutoFail_ >= 1) {
                dpfAutoFail_ = 0;
                dpfAutoIdx_++;
                if (dpfAutoIdx_ == DPF_PROF_OPEL && brand_ != BRAND_OPEL && brand_ != BRAND_UNKNOWN) {
                    dpfAutoIdx_++;
                }
                if (dpfAutoIdx_ == DPF_PROF_TOYOTA && brand_ != BRAND_TOYOTA && brand_ != BRAND_UNKNOWN) {
                    dpfAutoIdx_++;
                }
                if (dpfAutoIdx_ >= DPF_PROF_COUNT) dpfAutoIdx_ = DPF_PROF_RENAULT;
            }
        }
        dpfCycleOk_ = false;
    }

    bus::publishDpf(dpfState_);
    delay(40);
}

void ObdSource::pollAtf() {
    enum AtfKind : uint8_t { ATF_STD_BYTE, ATF_MAZDA16, ATF_FORD1674, ATF_VAG_DSG, ATF_TOY2182,
                             ATF_SUBARU_CVT, ATF_MITSU_2102, ATF_MITSU_2122, ATF_HONDA_2201 };
    struct AtfTarget { const char *hdr; const char *cmd; const char *tag; AtfKind kind; };
    static constexpr int kNumAtf = 14;
    static const AtfTarget kTargets[kNumAtf] = {
        { "ATSH 7E1", "228042", "628042", ATF_STD_BYTE   }, // 0: 2021-2026 Isuzu 4JJ3-TCX Aisin 6-spd Pan
        { "ATSH 7E2", "228042", "628042", ATF_STD_BYTE   }, // 1: Alt 2021+ Isuzu TCU header
        { "ATSH 7E2", "221940", "621940", ATF_STD_BYTE   }, // 2: 2008-2020 Isuzu D-Max / MU-X ATF Pan
        { "ATSH 7E1", "221E1C", "621E1C", ATF_MAZDA16    }, // 3: Mazda Skyactiv / modern Ford ATF Temp
        { "ATSH 7E1", "221674", "621674", ATF_FORD1674   }, // 4: Ford TCM ATF / DPS6 Clutch Temp
        { "ATSH 7E0", "221674", "621674", ATF_FORD1674   }, // 5: Ford PCM ATF Temp
        { "ATSH 7E1", "222104", "622104", ATF_VAG_DSG    }, // 6: VAG DSG (DQ250 / DQ381 / DQ500) Oil Temp
        { "ATSH 7E0", "2182",   "6182",   ATF_TOY2182    }, // 7: Toyota Global ATF Pan Temp (PCM)
        { "ATSH 7E1", "2182",   "6182",   ATF_TOY2182    }, // 8: Toyota Global ATF Pan Temp (TCM)
        { "ATSH 7E1", "221017", "621017", ATF_SUBARU_CVT }, // 9: Subaru Lineartronic CVT Fluid Temp
        { "ATSH 7E1", "2102",   "6102",   ATF_MITSU_2102 }, // 10: Mitsubishi Triton / Pajero Sport ATF Temp
        { "ATSH 7E1", "2122",   "6122",   ATF_MITSU_2122 }, // 11: Mitsubishi Triton MQ/MR Alt ATF Temp
        { "ATSH 7E1", "222201", "622201", ATF_HONDA_2201 }, // 12: Honda AT / CVT Fluid Temp (TCM)
        { "ATSH 7E0", "222201", "622201", ATF_HONDA_2201 }, // 13: Honda AT / CVT Fluid Temp (PCM)
    };
    auto eligible = [&](int i) -> bool {
        const AtfKind k = kTargets[i].kind;
        if (k == ATF_STD_BYTE)   return brand_ == BRAND_ISUZU      || brand_ == BRAND_UNKNOWN;
        if (k == ATF_MAZDA16)    return brand_ == BRAND_MAZDA      || brand_ == BRAND_FORD || brand_ == BRAND_UNKNOWN;
        if (k == ATF_FORD1674)   return brand_ == BRAND_FORD       || brand_ == BRAND_UNKNOWN;
        if (k == ATF_VAG_DSG)    return brand_ == BRAND_VAG        || brand_ == BRAND_UNKNOWN;
        if (k == ATF_TOY2182)    return brand_ == BRAND_TOYOTA     || brand_ == BRAND_UNKNOWN;
        if (k == ATF_SUBARU_CVT) return brand_ == BRAND_SUBARU     || brand_ == BRAND_UNKNOWN;
        if (k == ATF_MITSU_2102 || k == ATF_MITSU_2122) return brand_ == BRAND_MITSUBISHI || brand_ == BRAND_UNKNOWN;
        if (k == ATF_HONDA_2201) return brand_ == BRAND_HONDA      || brand_ == BRAND_UNKNOWN;
        return true;
    };
    int idx = (atfLocked_ >= 0) ? atfLocked_ : (atfProbe_ % kNumAtf);
    if (atfLocked_ < 0) {
        bool found = false;
        for (int tries = 0; tries < kNumAtf; tries++) {
            int cand = (atfProbe_ + tries) % kNumAtf;
            if (eligible(cand)) { idx = cand; atfProbe_ = (uint8_t)cand; found = true; break; }
        }
        if (!found) return;
    }
    const AtfTarget &t = kTargets[idx];
    if (elm(t.hdr, 1000)) {
        if (t.kind == ATF_VAG_DSG) {
            elm("1003", 800); // VAG DSG TCU requires Extended Diagnostic Session for UDS DIDs
        }
        if (elm(t.cmd, 1500)) {
            float tempC = 0.0f;
            bool ok = false;
            if (t.kind == ATF_MAZDA16) {
                uint16_t raw = 0;
                if (obdParseUds16(resp_, t.tag, raw) == OBD_OK) {
                    tempC = (int16_t)raw / 16.0f;
                    ok = (tempC >= -40.0f && tempC <= 200.0f);
                }
            } else if (t.kind == ATF_FORD1674) {
                ok = (obdParseFordAtf1674(resp_, tempC) == OBD_OK);
            } else if (t.kind == ATF_VAG_DSG) {
                ok = (obdParseVagDsgTemp(resp_, tempC) == OBD_OK);
            } else if (t.kind == ATF_TOY2182) {
                ok = (obdParseToyAtf2182(resp_, tempC) == OBD_OK);
            } else if (t.kind == ATF_SUBARU_CVT) {
                ok = (obdParseSubaruCvtTemp(resp_, tempC) == OBD_OK);
            } else if (t.kind == ATF_MITSU_2102) {
                ok = (obdParseMitsuAtf2102(resp_, tempC) == OBD_OK);
            } else {
                ok = (obdParseAtfByte(resp_, t.tag, tempC) == OBD_OK);
            }
            if (ok) {
                atfLocked_ = (int8_t)idx;
                nodataRun_ = 0;
                errors_ = 0;
                bus::publish(CH_ATF, tempC);
                bus::setLink(Link::Live, "");
                // On Mazda Skyactiv, also poll TCU gear position (221E12)
                if (t.kind == ATF_MAZDA16 && (brand_ == BRAND_MAZDA || brand_ == BRAND_UNKNOWN) && elm("221E12", 1200)) {
                    const char *gp = strstr(resp_, "621E12");
                    if (gp && strlen(gp + 6) >= 2) {
                        int g = obdHexByte(gp + 6);
                        if (g >= 1 && g <= 6) bus::publish(CH_GEAR, (float)g);
                        else if (g == 50 || g == 70) bus::publish(CH_GEAR, 0.0f); // N / P
                    }
                }
            } else if (atfLocked_ < 0) {
                atfProbe_ = (uint8_t)((idx + 1) % kNumAtf);
            }
        } else if (!SerialBT.connected()) {
            retryIn(500, S_CONNECT, "BT LOST");
            return;
        } else {
            elmAbortAndSync();
        }
    }
    if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
    delay(30);
}

void ObdSource::pollOil22() {
    auto try221310 = [&](float &tempC) -> bool {
        if (!elm("221310", 1500)) return false;
        uint16_t raw = 0;
        if (obdParseUds16(resp_, "621310", raw) != OBD_OK || raw == 0xFFFF) return false;
        float t = (float)raw / 100.0f - 40.0f;
        if (t < -40.0f || t > 200.0f) return false;
        tempC = t;
        return true;
    };
    auto try22F45C = [&](float &tempC) -> bool {
        if (!elm("22F45C", 1500)) return false;
        return obdParseAtfByte(resp_, "62F45C", tempC) == OBD_OK;
    };
    auto try22202F = [&](float &tempC) -> bool {
        // VAG EA888 / EA288 UDS oil temp (K*10 or byte-40 fallback)
        if (!elm("22202F", 1500)) return false;
        uint16_t raw = 0;
        if (obdParseUds16(resp_, "62202F", raw) == OBD_OK && raw != 0xFFFF) {
            float t = (float)raw * 0.1f - 273.15f;
            if (t >= -40.0f && t <= 200.0f) { tempC = t; return true; }
        }
        return obdParseAtfByte(resp_, "62202F", tempC) == OBD_OK;
    };
    auto try222007 = [&](float &tempC) -> bool {
        // Renault / Dacia UDS oil temp ((A*256+B)/10 - 40 or byte-40 fallback)
        if (!elm("222007", 1500)) return false;
        uint16_t raw = 0;
        if (obdParseUds16(resp_, "622007", raw) == OBD_OK && raw != 0xFFFF) {
            float t = (float)raw * 0.1f - 40.0f;
            if (t >= -40.0f && t <= 200.0f) { tempC = t; return true; }
        }
        return obdParseAtfByte(resp_, "622007", tempC) == OBD_OK;
    };

    bool ok = false;
    float tempC = 0.0f;
    int8_t matched = -1;
    // Note (v3.12.1): BMW X1 U11 B47 DID 224425 removed — stayed stuck at 0x0060 (~9.6/10 C)
    // while real cluster oil temp climbed to 32 C (not the true oil temp sensor).
    if (elm("ATSH 7E0", 1000)) {
        if (oil22Locked_ == 0) {
            ok = try221310(tempC); matched = 0;
        } else if (oil22Locked_ == 1) {
            ok = try22F45C(tempC); matched = 1;
        } else if (oil22Locked_ == 2) {
            ok = try22202F(tempC); matched = 2;
        } else if (oil22Locked_ == 3) {
            ok = try222007(tempC); matched = 3;
        } else {
            if (brand_ == BRAND_VAG) {
                if (try22202F(tempC)) { ok = true; matched = 2; }
                else if (SerialBT.connected() && try22F45C(tempC)) { ok = true; matched = 1; }
            } else if (brand_ == BRAND_RENAULT) {
                if (try222007(tempC)) { ok = true; matched = 3; }
                else if (SerialBT.connected() && try22F45C(tempC)) { ok = true; matched = 1; }
            } else {
                if (try221310(tempC)) { ok = true; matched = 0; }
                else if (SerialBT.connected() && try22F45C(tempC)) { ok = true; matched = 1; }
            }
        }
        if (ok) {
            if (oil22Locked_ < 0) {
                static const char *const kOilNames[5] = { "221310", "22F45C", "22202F", "222007", "224425" };
                Log.printf("[obd] Oil Mode22 locked: %s (%.1f C)\n", kOilNames[matched], (double)tempC);
            }
            oil22Locked_ = matched;
            oil22Fails_ = 0;
            nodataRun_ = 0;
            errors_ = 0;
            bus::publish(CH_OIL, tempC);
            bus::setLink(Link::Live, "");
        } else if (!SerialBT.connected()) {
            retryIn(500, S_CONNECT, "BT LOST");
            return;
        } else if (oil22Locked_ < 0) {
            if (++oil22Fails_ >= 3) {
                oil22Locked_ = -2;
                Log.println("[obd] Oil Mode22 unsupported, retiring");
            }
        }
    } else if (!SerialBT.connected()) {
        retryIn(500, S_CONNECT, "BT LOST");
        return;
    } else {
        elmAbortAndSync();
    }
    if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
    delay(30);
}

// Native BMW EGS/7DCT Transmission live gear (ATSH 6F1, ATCEA 18, ATCRA 618 -> 22DA2E)
// Verified on BMW X1 U11 (WBA11EG0505109476): 618 F1 05 62 DA 2E <cur> <target>
void ObdSource::pollBmwGear() {
    bool ok = false;
    int gear = -1;
    if (elm("ATSH 6F1", 800) && elm("ATCEA 18", 800) && elm("ATCRA 618", 800)) {
        if (elm("22DA2E", 1000) && obdParseBmwGear(resp_, gear) == OBD_OK) {
            ok = true;
            bmwGearState_ = 1;
            bmwGearFails_ = 0;
            nodataRun_ = 0;
            errors_ = 0;
            bus::publish(CH_GEAR, (float)gear);
            bus::setLink(Link::Live, "");
        }
    }
    // Always restore standard OBD broadcast header and clear BMW extended address/filter
    elm("ATCEA", 800);
    elm("ATCRA", 800);
    elm("ATAR", 800);
    if (!elm("ATSH 7DF", 1000)) { elmAbortAndSync(); elm("ATSH 7DF", 1000); }
    if (!ok) {
        if (!SerialBT.connected()) {
            retryIn(500, S_CONNECT, "BT LOST");
            return;
        }
        if (bmwGearState_ == 0 && ++bmwGearFails_ >= 5) {
            bmwGearState_ = -1;
            Log.println("[obd] BMW 22DA2E gear unsupported, retiring");
        }
    }
}

#if defined(EDITH_SX4_BETA)
void ObdSource::pollSx4Can2100() {
    if (!SerialBT.connected()) {
        sx4Can2100_ = false;
        retryIn(500, S_CONNECT, "BT LOST");
        return;
    }
    SuzukiCan2100Data sx = {};
    if (elm("2100", 1500) && obdParseSuzukiCan2100(resp_, sx) == OBD_OK) {
        sx4Fails_ = 0;
        errors_ = 0;
        nodataRun_ = 0;
        lastRpm_ = sx.rpm;
        lastRpmMs_ = millis();
        bus::publish(CH_RPM,         sx.rpm);
        bus::publish(CH_SPEED,       sx.speedKmh);
        bus::publish(CH_COOLANT,     sx.coolantC);
        bus::publish(CH_VOLTAGE,     sx.battV);
        bus::publish(CH_IAT,         sx.iatC);
        bus::publish(CH_THROTTLE,    sx.tpsPct);
        bus::publish(CH_ENGINE_LOAD, sx.loadPct);
        bus::publish(CH_MAF,         sx.maf);
        bus::publish(CH_TIMING,      sx.ignDeg);
        bus::publish(CH_BARO,        sx.baroKpa);
        bus::publish(CH_STFT1,       sx.stftPct);
        bus::publish(CH_LTFT1,       sx.ltftPct);
        bus::publish(CH_O2_V1,       sx.o2V);
        bus::publish(CH_FUEL_STATUS1, (float)sx.fuelStatus);
        publishLink(Link::Live, "SX4 2100");
        delay(60); // ~6-8 Hz smooth refresh without hammering ECU
        return;
    }
    if (++sx4Fails_ >= 8) {
        Log.printf("[sx4] 2100 failed %u times, re-searching\n", sx4Fails_);
        sx4Can2100_ = false;
        sx4Fails_ = 0;
        elmAbortAndSync();
        elm("ATCRA", 800);
        elm("ATAR", 800);
        elm("ATSH 7DF", 800);
        elm("ATSP0", 1500);
        retryIn(1000, S_SEARCH, "SX4 RETRY");
        return;
    }
    delay(80);
}
#endif
