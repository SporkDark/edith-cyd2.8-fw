// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/log_tee.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <esp_partition.h>
#include <esp_heap_caps.h>
#include <string.h>
#include <stdlib.h>
#include "config.h"

// The console the core itself would have called "Serial".
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
#define LOG_CONSOLE USBSerial
#else
#define LOG_CONSOLE Serial0
#endif

namespace {

constexpr uint8_t  LOG_MAX_LINE  = 180;   // one datagram per line, well under the MTU
constexpr uint16_t LOG_DEF_PORT  = 5000;
constexpr uint16_t LOG_LOCAL_PORT = 12345;  // our UDP socket; the PC listener does not care
constexpr uint32_t LOG_DEF_GATE  = 95000; // free heap needed before WiFi may come up.
// This is only the second line of defence — the real rule is radio state (gRadio below).
// Measured on this board 2026-11-02: with the Bluetooth controller resident the heap is
// 61 KB free with a 47 KB largest block, esp_wifi_start answers ESP_ERR_NO_MEM, and the
// half-started wifi task then hangs until task_wdt aborts the panel. A "maybe it fits"
// threshold is a reboot at the track, so this number stays high and radio state decides.
constexpr uint32_t LOG_DEF_FLOOR = 25000; // once up, hand WiFi back below this: the OBD link
constexpr uint8_t  LOG_MAX_TRIPS = 3;     // is the reason the panel exists, the log is not
constexpr uint32_t LOG_RETRY_MS  = 8000;
constexpr uint8_t  LOG_MAX_TRIES = 12;    // then stop nagging the user about a wrong password

char     gLine[LOG_MAX_LINE];
uint16_t gLen = 0;

// Console mute. Measured 2026-11-03: the panic line and the app's own log writes go out the
// same UART0 with no arbitration, and the two collided into
// "***ERROR*** A stack overflow in task d type  obd=AA:BB:CC:DD:EE:FF has been deti<garbage>"
// — the task name, the one thing the crash had to tell us, was lost. quiet=on stops the app
// from touching the UART so the next panic prints alone; the RAM ring and UDP keep filling,
// so "logdump" and the LOG page still show everything that happened before it.
bool gQuiet = false;

// --- RAM ring (see the logbuf block in log_tee.h) -----------------------------
constexpr uint8_t  RB_LINES = 96;      // ~4 minutes of a Bluetooth hunt
constexpr uint8_t  RB_CAP   = 64;      // stored line, including the terminator
char     gRing[RB_LINES][RB_CAP];
uint32_t gStamp[RB_LINES];
uint8_t  gHead = 0;                    // slot the next line lands in
uint8_t  gHeld = 0;
bool     gMute = false;                // while logdump prints, its own lines must not be stored

// --- the copy that outlives the 12 V ------------------------------------------------
// The ring is DRAM: pull the plug at the bike — which is exactly what you must do to walk it
// back to a PC — and everything the OBD link did is gone. This board has no SD card and WiFi
// cannot start next to the Bluetooth controller, so the only survivor is raw flash. 64 KB was
// Written only when the rider asks (tap on the LOG header / "logsave"), so the erase stall —
// a few tens of ms — lands on a parked bike, not in a corner.
constexpr uint32_t SNAP_MAGIC = 0x314C4445;   // "EDL1"
constexpr size_t   SNAP_SECTORS = 8192;       // two sectors: sizeof(RingSnap) is 6544

struct RingSnap {
    uint32_t magic;
    uint16_t n;                    // lines stored, oldest first
    uint16_t cap;                  // RB_CAP, so a reader knows the row width it was written with
    uint32_t uptimeMs;             // millis() at the moment of the save
    uint32_t stamp[RB_LINES];
    char     text[RB_LINES][RB_CAP];
};

// The 912 KB "spiffs" partition that the framework's own huge_app table places after the app.
// Nothing ever goes into it — no filesystem is uploaded, this panel has no card and no OTA — and
// the project's huge_app.csv is not the file that gets flashed (PlatformIO resolves that bare
// name to the framework's built-in table), so the way to claim the dead space is to look it up
// by name at runtime instead of editing a table that would move app0.
const esp_partition_t *snapPartition() {
    static const esp_partition_t *cached = nullptr;
    if (!cached)
        cached = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY,
                                          "spiffs");
    return cached;
}

bool isChatter(const char *s) {
    // [probe] prints every touch read and [ui] every frame time — both would flood the ring.
    return !strncmp(s, "[probe]", 7) || !strncmp(s, "[ui]", 4);
}

void ringPush(const char *s, uint16_t n) {
    if (gMute) return;
    while (n && s[n - 1] == '\r') n--;         // println() on this core ends lines with \r\n
    if (!n || isChatter(s)) return;
    bool cut = n >= RB_CAP;
    if (cut) n = RB_CAP - 2;                   // long line: keep its head and mark the cut
    char *slot = gRing[gHead];
    memcpy(slot, s, n);
    if (cut) { slot[n++] = '~'; }
    slot[n] = 0;                       // terminate before the slot is published
    gStamp[gHead] = millis();
    gHead = (uint8_t)((gHead + 1) % RB_LINES);
    if (gHeld < RB_LINES) gHeld++;     // published last: a reader never sees a half line
}

char gSsid[33], gPass[65];
bool     gWanted = false;
bool     gUp = false;
bool     gRadio = false;        // Bluetooth controller resident — WiFi must not try
bool     gRadioSaid = false;
uint32_t gTryMs = 0, gTries = 0;
uint32_t gSent = 0, gLost = 0;
uint32_t gGate = LOG_DEF_GATE, gFloor = LOG_DEF_FLOOR;
uint8_t  gTrips = 0;

IPAddress  gTarget((uint32_t)0xFFFFFFFF);   // 255.255.255.255 until udp= says otherwise
uint16_t   gPort = LOG_DEF_PORT;
WiFiUDP    gUdp;
SemaphoreHandle_t gBus;                       // log() runs on both cores; UDP send must not interleave

void shipLine() {
    if (!gLen) return;
    gLine[gLen] = 0;
    const uint16_t n = gLen;
    gLen = 0;
    ringPush(gLine, n);                      // the RAM ring: armed or not, WiFi or not
    if (!gWanted) return;
    if (!gUp) { gLost++; return; }                // counts LINES dropped, so sent/lost read alike
    if (!gBus || xSemaphoreTake(gBus, 0) != pdTRUE) { gLost++; return; }  // never block a log line
    gUdp.beginPacket(gTarget, gPort);
    gUdp.printf("%lu ", (unsigned long)millis());   // so the PC can reorder lost packets
    gUdp.write((const uint8_t *)gLine, n);
    gUdp.println();
    if (gUdp.endPacket() == 1) gSent++; else gLost++;
    xSemaphoreGive(gBus);
}

// Tear the station down but keep the intention, so poll() can come back when the heap
// does. gUdp.stop() first: it holds the 1460 B transmit buffer.
void release() {
    gUp = false;
    gLen = 0;
    gUdp.stop();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    gTries = 0;
    gTryMs = millis();          // do not immediately re-associate into the same dip
}

bool loadPrefs() {
    Preferences p;
    if (!p.begin(SETTINGS_NVS_NS, true)) return false;
    gSsid[0] = 0; gPass[0] = 0;
    char ip[28]; ip[0] = 0;
    p.getString("wssid", gSsid, sizeof gSsid);          // char*,size overload returns bytes read
    p.getString("wpass", gPass, sizeof gPass);
    p.getString("wip", ip, sizeof ip);
    p.end();
    gSsid[sizeof gSsid - 1] = 0;
    gPass[sizeof gPass - 1] = 0;
    ip[sizeof ip - 1] = 0;
    if (ip[0]) {                      // re-apply the saved target without printing the password
        char *colon = strchr(ip, ':');
        if (colon) { *colon = 0; gPort = (uint16_t)atoi(colon + 1); }
        if (strcmp(ip, "broadcast") == 0) gTarget = IPAddress((uint32_t)0xFFFFFFFF);
        else gTarget.fromString(ip);
    }
    return gSsid[0] != 0;
}

void savePrefs(const char *ssid, const char *pass) {
    Preferences p;
    if (!p.begin(SETTINGS_NVS_NS, false)) return;
    p.putString("wssid", ssid ? ssid : "");
    p.putString("wpass", pass ? pass : "");
    p.end();
}

}  // namespace

// ===================== LogTee ===============================================
void LogTee::begin(unsigned long baud) { LOG_CONSOLE.begin(baud); }
int LogTee::available() { return LOG_CONSOLE.available(); }
int LogTee::read()      { return LOG_CONSOLE.read(); }
int LogTee::peek()      { return LOG_CONSOLE.peek(); }

size_t LogTee::write(uint8_t c) {
    if (!gQuiet) LOG_CONSOLE.write(c);
    // Lines are assembled even when nothing is armed: the RAM ring has to fill at the bike,
    // where WiFi cannot run alongside the Bluetooth controller.
    if (c == '\n') shipLine();
    else if (gLen < LOG_MAX_LINE - 1) gLine[gLen++] = (char)c;
    else { gLine[gLen] = 0; shipLine(); }     // long line: cut, ship what we have
    return 1;
}

LogTee Log;

// ===================== wlog ==================================================
namespace wlog {

void boot() {
    gBus = xSemaphoreCreateMutex();
    if (!loadPrefs()) {
        Log.println("[wifi] not configured - type  wifi=SSID|PASSWORD  (saved to NVS)");
        return;
    }
    // Credentials are kept but NOT armed. This board cannot host the WiFi stack next to
    // a resident Bluetooth controller (ESP_ERR_NO_MEM then a watchdog abort - measured
    // 2026-11-02), and the ELM327 link is the reason the panel exists, so Bluetooth wins
    // by default and logging is a deliberate choice: obd=off, then wifi=on.
    Log.printf("[wifi] credentials kept for '%s' - idle. wifi=on ships logs, target %s:%u\n",
               gSsid, gTarget.toString().c_str(), (unsigned)gPort);
}

void stop() {
    if (!gWanted) { Log.println("[wifi] not active"); return; }
    gWanted = false;
    release();
    Log.printf("[wifi] off (heap %lu) - shipping stopped, credentials kept\n",
               (unsigned long)ESP.getFreeHeap());
}

void poll() {
    if (!gWanted) return;
    if (gRadio) {
        // The hard rule, not a threshold: while the Bluetooth controller is resident the
        // WiFi stack cannot start, and trying ends with task_wdt abort + reboot.
        if (gUp) {
            Log.println("[wifi] Bluetooth took the radio back - releasing WiFi");
            release();
        } else if (!gRadioSaid) {
            gRadioSaid = true;
            Log.println("[wifi] waiting: Bluetooth holds the RAM this board has only one of -"
                        " obd=off releases it");
        }
        return;
    }
    gRadioSaid = false;
    const wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
        if (!gUp) {
            gUp = true; gTries = 0;
            gUdp.stop();
            gUdp.begin(LOG_LOCAL_PORT);      // the socket only exists once there is an interface
            Log.printf("[wifi] up ip=%s rssi=%d heap=%lu -> %s:%u\n",
                       WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                       (unsigned long)ESP.getFreeHeap(), gTarget.toString().c_str(), (unsigned)gPort);
        } else if (ESP.getFreeHeap() < gFloor) {
            // The scan bursts and the connection both take RAM out of the same pool the
            // WiFi stack is sitting in. Losing the log beats losing the OBD link, so the
            // shipper gets evicted — and retried once the heap recovers, up to a few times.
            Log.printf("[wifi] heap %lu under %lu - handing WiFi back to the OBD link\n",
                       (unsigned long)ESP.getFreeHeap(), (unsigned long)gFloor);
            release();
            if (++gTrips >= LOG_MAX_TRIPS) {
                gWanted = false;
                Log.println("[wifi] off after hand-backs - this panel cannot keep WiFi and"
                            " Bluetooth up at once; wifi=SSID|PASS to try again");
            }
        }
        return;
    }
    if (gUp) { gUp = false; gUdp.stop(); Log.println("[wifi] link lost, retrying"); }
    if ((uint32_t)(millis() - gTryMs) < LOG_RETRY_MS) return;
    gTryMs = millis();
    if (gTries >= LOG_MAX_TRIES) {
        Log.println("[wifi] giving up (SSID or password wrong? wifi=… to set again)");
        gWanted = false;
        return;
    }
    const uint32_t heap = ESP.getFreeHeap();
    if (heap < gGate) {
        // maxAlloc is the one that predicts a refusal: WiFi wants a few large contiguous
        // blocks, so 60 KB free chopped into 4 KB pieces still cannot host it.
        Log.printf("[wifi] skip attempt: heap=%lu maxAlloc=%lu under gate=%lu - OBD link keeps the RAM\n",
                   (unsigned long)heap, (unsigned long)ESP.getMaxAllocHeap(),
                   (unsigned long)gGate);
        return;
    }
    gTries++;
    WiFi.mode(WIFI_STA);                    // non-blocking: poll() watches for WL_CONNECTED
    WiFi.begin(gSsid, gPass);
    Log.printf("[wifi] trying '%s' (%u/%u, heap %lu)\n", gSsid, (unsigned)gTries,
               (unsigned)LOG_MAX_TRIES, (unsigned long)heap);
}

void status() {
    Log.printf("[wifi] %s ssid=%s ip=%s rssi=%d heap=%lu sent=%lu lost=%lu target=%s:%u"
               " gate=%lu floor=%lu trips=%u\n",
               gWanted ? (gUp ? "UP" : "connecting") : "OFF",
               gSsid[0] ? gSsid : "-", WiFi.localIP().toString().c_str(),
               gUp ? WiFi.RSSI() : 0, (unsigned long)ESP.getFreeHeap(),
               (unsigned long)gSent, (unsigned long)gLost, gTarget.toString().c_str(),
               (unsigned)gPort, (unsigned long)gGate, (unsigned long)gFloor,
               (unsigned)gTrips);
}

bool active() { return gWanted; }

void setRadioBusy(bool busy) { gRadio = busy; }

void setTarget(const char *ipPort) {
    char buf[28];
    strlcpy(buf, ipPort, sizeof buf);
    char *colon = strchr(buf, ':');
    const uint16_t port = colon ? (uint16_t)atoi(colon + 1) : gPort;
    if (colon) *colon = 0;
    IPAddress ip;
    if (strcmp(buf, "broadcast") == 0) ip = IPAddress((uint32_t)0xFFFFFFFF);
    else if (!ip.fromString(buf)) { Log.println("[wifi] bad ip - use udp=192.168.1.50[:5000] or udp=broadcast"); return; }
    gTarget = ip;
    if (port >= 1 && port <= 65535) gPort = port;
    char saved[32];
    snprintf(saved, sizeof saved, "%s:%u", gTarget.toString().c_str(), (unsigned)gPort);
    Preferences p;                            // remembered, but never with the password in it
    if (p.begin(SETTINGS_NVS_NS, false)) { p.putString("wip", saved); p.end(); }
    Log.printf("[wifi] target -> %s:%u%s\n", gTarget.toString().c_str(), (unsigned)gPort,
               gWanted ? " (reopening socket)" : "");
    if (gWanted && gUp) { gUdp.stop(); gUdp.begin(LOG_LOCAL_PORT); }
}

// Returns true when the line was ours (so the caller stops parsing it).
bool command(const char *line) {
    if (!strncmp(line, "quiet=", 6)) {
        const char *v = line + 6;
        if (strcmp(v, "on") && strcmp(v, "off")) {
            Log.println("[log] quiet=on  or  quiet=off");
            return true;
        }
        const bool on = !strcmp(v, "on");
        if (on && !gQuiet) {
            // print the warning first, then go deaf: after this nothing comes out of the app,
            // so whatever the core prints alone (panic, stack canary, reboot reason) survives.
            Log.println("[log] console MUTED - only the crash printer will write from now on."
                        " the ring still fills: quiet=off or  logdump  after it restarts.");
            gQuiet = true;
        } else if (!on && gQuiet) {
            gQuiet = false;
            Log.println("[log] console unmuted");
        }
        return true;
    }
    if (!strncmp(line, "wifi=", 5)) {
        const char *v = line + 5;
        if (!strcmp(v, "off")) { stop(); return true; }
        if (!strcmp(v, "on")) {
            if (!gSsid[0]) { Log.println("[wifi] no credentials - wifi=SSID|PASSWORD first"); return true; }
            gWanted = true; gUp = false; gTries = 0; gTryMs = 0; gTrips = 0; gRadioSaid = false;
            Log.printf("[wifi] armed for '%s' (target %s:%u, heap %lu, Bluetooth %s)\n",
                       gSsid, gTarget.toString().c_str(), (unsigned)gPort,
                       (unsigned long)ESP.getFreeHeap(), gRadio ? "STILL HOLDING THE RAM" : "free");
            return true;
        }
        if (!strcmp(v, "clear")) {
            stop(); gSsid[0] = 0; gPass[0] = 0; savePrefs("", "");
            Log.println("[wifi] credentials cleared from NVS");
            return true;
        }
        const char *bar = strchr(v, '|');
        if (!bar) { Log.println("[wifi] use wifi=SSID|PASSWORD"); return true; }
        const size_t sLen = (size_t)(bar - v);
        if (sLen >= sizeof gSsid || strlen(bar + 1) >= sizeof gPass) {
            Log.println("[wifi] SSID max 32 / password max 63 characters");
            return true;
        }
        memcpy(gSsid, v, sLen); gSsid[sLen] = 0;
        strlcpy(gPass, bar + 1, sizeof gPass);
        savePrefs(gSsid, gPass);
        Log.printf("[wifi] saved '%s' (password kept out of the log) - connecting\n", gSsid);
        gWanted = true; gUp = false; gTries = 0; gTryMs = 0; gTrips = 0;
        return true;
    }
    if (!strncmp(line, "udp=", 4)) { setTarget(line + 4); return true; }
    if (!strcmp(line, "wstat"))   { status(); return true; }
    // Bench tuning only — never saved. A field build should already carry the right
    // numbers, these exist so one flash can sweep the coexistence limit.
    if (!strncmp(line, "wgate=", 6)) {
        const long v = atol(line + 6);
        if (v < 4000 || v > 200000) { Log.println("[wifi] wgate=4000..200000 (bytes free needed to start WiFi)"); return true; }
        gGate = (uint32_t)v;
        Log.printf("[wifi] gate -> %lu (heap now %lu, maxAlloc %lu, %s)\n", (unsigned long)gGate,
                   (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMaxAllocHeap(),
                   gWanted ? (gUp ? "up" : "connecting") : "OFF");
        if (gSsid[0] && (!gWanted || !gUp)) { gWanted = true; gTries = 0; gTryMs = 0; gTrips = 0; }
        else if (!gSsid[0]) Log.println("[wifi] no credentials - wifi=SSID|PASSWORD first");
        return true;
    }
    if (!strncmp(line, "wflo=", 5)) {
        const long v = atol(line + 5);
        if (v < 2000 || v > 200000) { Log.println("[wifi] wflo=2000..200000 (bytes free before WiFi hands RAM back)"); return true; }
        gFloor = (uint32_t)v;
        Log.printf("[wifi] floor -> %lu (heap now %lu)\n", (unsigned long)gFloor,
                   (unsigned long)ESP.getFreeHeap());
        return true;
    }
    return false;
}

}  // namespace wlog

// ===================== logbuf ================================================
namespace logbuf {

int count() { return gHeld; }

uint32_t stamp(int i) {
    if (i < 0 || i >= gHeld) return 0;
    // gHeld lines sit at the tail of the ring, oldest first.
    return gStamp[(uint8_t)((gHead + i - gHeld + RB_LINES * 2) % RB_LINES)];
}

const char *line(int i) {
    if (i < 0 || i >= gHeld) return "";
    return gRing[(uint8_t)((gHead + i - gHeld + RB_LINES * 2) % RB_LINES)];
}

void dump(const char *filter) {
    // One snapshot: the OBD task keeps writing while we print, and line(i) maps through the
    // live head — without this the tail of a dump would shift under itself.
    const uint8_t head = gHead, held = gHeld;
    gMute = true;                      // what we print here is a copy of the ring, not news
    Log.printf("[log] %d line(s) kept, %lu s since boot (touch/frame lines are not stored)\n",
               (int)held, (unsigned long)(millis() / 1000));
    for (uint8_t k = 0; k < held; k++) {
        const uint8_t slot = (uint8_t)((head + k - held + RB_LINES * 2) % RB_LINES);
        const char *s = gRing[slot];
        if (filter && *filter && !strstr(s, filter)) continue;
        Log.printf("+%5lu  %s\n", (unsigned long)(gStamp[slot] / 1000), s);
    }
    gMute = false;
}

// Copy the ring into the "spiffs" partition. Returns the number of lines written, or -1.
int save() {
    const esp_partition_t *p = snapPartition();
    if (!p || p->size < sizeof(RingSnap)) {
        Log.println("[log] no 'spiffs' partition in this image - cannot save");
        return -1;
    }
    RingSnap *s = (RingSnap *)heap_caps_malloc(sizeof(RingSnap), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s) { Log.println("[log] save failed: no free RAM for the snapshot"); return -1; }
    const uint8_t head = gHead, held = gHeld;      // one snapshot, the OBD task keeps appending
    memset(s, 0, sizeof *s);
    s->magic = SNAP_MAGIC;
    s->cap = RB_CAP;
    s->n = held;
    s->uptimeMs = millis();
    for (uint8_t k = 0; k < held; k++) {
        const uint8_t slot = (uint8_t)((head + k - held + RB_LINES * 2) % RB_LINES);
        memcpy(s->text[k], gRing[slot], RB_CAP);
        s->stamp[k] = gStamp[slot];
    }
    esp_err_t e = esp_partition_erase_range(p, 0, SNAP_SECTORS);
    if (e == ESP_OK) e = esp_partition_write(p, 0, s, sizeof *s);
    free(s);
    Log.printf("[log] %s: %d line(s) -> flash at +%lus (this copy does survive the plug; "
               "read it back with logdump=f)\n",
               e == ESP_OK ? "SAVED" : "SAVE FAILED", (int)held,
               (unsigned long)(millis() / 1000));
    return e == ESP_OK ? (int)held : -1;
}

// How many lines the flash copy holds, without pulling 6.5 KB through RAM. 0 = nothing saved.
int flashLines() {
    const esp_partition_t *p = snapPartition();
    if (!p) return 0;
    uint32_t hdr[4];
    if (esp_partition_read(p, 0, hdr, sizeof hdr) != ESP_OK) return 0;
    if (hdr[0] != SNAP_MAGIC) return 0;
    const uint16_t n = (uint16_t)hdr[1], cap = (uint16_t)(hdr[1] >> 16);
    return (cap == RB_CAP && n <= RB_LINES) ? (int)n : 0;
}

void dumpFlash(const char *filter) {
    const int n = flashLines();
    if (!n) { Log.println("[log] flash copy is empty - tap the LOG header (or type logsave) first"); return; }
    const esp_partition_t *p = snapPartition();
    RingSnap *s = (RingSnap *)heap_caps_malloc(sizeof(RingSnap), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s) { Log.println("[log] no free RAM to read the flash copy"); return; }
    if (esp_partition_read(p, 0, s, sizeof *s) != ESP_OK) {
        free(s);
        Log.println("[log] flash copy could not be read");
        return;
    }
    gMute = true;
    Log.printf("[log] FLASH copy: %d line(s), saved at +%lu s uptime - this run has been "
               "unplugged since\n", (int)s->n, (unsigned long)(s->uptimeMs / 1000));
    for (uint16_t k = 0; k < s->n; k++) {
        s->text[k][RB_CAP - 1] = 0;
        if (filter && *filter && !strstr(s->text[k], filter)) continue;
        Log.printf("+%5lu  %s\n", (unsigned long)(s->stamp[k] / 1000), s->text[k]);
    }
    gMute = false;
    free(s);
}

}  // namespace logbuf
