// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Log sink: every log line still goes to the USB console, and when WiFi is up it is
// also shipped as one UDP datagram to the garage PC.
//
// Why a sink object instead of a #define: the app has ~90 Serial.printf sites in three
// files, and all of them must reach the network without any of them knowing about WiFi.
// LogTee derives from Stream, so the call sites keep working unchanged (print/println/
// printf/available/read) — only the object name changes from Serial to Log.
//
// UDP, not TCP: a log line that is lost is a log line nobody needs re-sent, and a TCP
// client that blocks during an ELM327 request would stall the shift bar.
//
// Nothing here touches the radio until the console says "wifi=on": on this board the
// WiFi stack cannot coexist with a resident Bluetooth controller, and a refused
// esp_wifi_start does not fail quietly — the wifi task hangs and the watchdog reboots
// the panel. Boot only loads the credentials from NVS and stays idle.
#include <Arduino.h>

namespace wlog {

void boot();                       // load saved credentials; connect on the first poll()
void poll();                       // non-blocking connect/retry + radio and heap gates
void stop();                       // WIFI_OFF, which gives its RAM back to the app
void status();                     // one [wifi] line: state, ip, rssi, heap, sent/lost
void setTarget(const char *ipPort);// "192.168.1.50:5000" or "broadcast"
void setRadioBusy(bool busy);      // Bluetooth controller resident: poll() must not try
bool active();                     // true while shipping is wanted

// serial console: wifi=SSID|PASSWORD · wifi=on · wifi=off · wifi=clear
//                 udp=IP[:PORT] · wstat · wgate=NNNN · wflo=NNNN
//                 quiet=on|off  (stop the app writing to the UART, see log_tee.cpp: a panic
//                 line shares that UART with ~90 log sites and its task name gets shredded)
bool command(const char *line);    // true if this line was a wlog command

}  // namespace wlog

// --- The last ~96 log lines, kept in RAM --------------------------------------
// Why: this board cannot run WiFi next to the Bluetooth controller, so the field where the
// OBD link actually misbehaves is exactly the place UDP logging cannot be used. The ring is
// written by LogTee::write() on every line regardless of WiFi, and two readers consume it:
// the LOG page on the panel (photograph it at the bike) and "logdump" over USB when the
// panel is back on the bench.
// Touch/UI chatter is not stored — it would push four minutes of [obd] lines out of the
// ring at roughly one line per second.
namespace logbuf {

int      count();            // lines held, oldest first
uint32_t stamp(int i);       // millis() when that line was written
const char *line(int i);     // NUL-terminated, at most 63 characters
void     dump(const char *filter);  // print the whole ring; filter = substring or null

// The ring is DRAM, so it dies with the OBD port's 12 V — and unplugging it is how you get the
// panel back to a PC. These three put the same 96 lines into the unused "spiffs" flash partition
// (912 KB after the app), which survives the plug with no card and no radio.
int  save();                       // copy the ring to flash; lines written, -1 if it failed
int  flashLines();                 // lines waiting in the flash copy, 0 = empty
void dumpFlash(const char *filter);// print that copy over the console

}  // namespace logbuf

class LogTee : public Stream {
  public:
    void begin(unsigned long baud);
    size_t write(uint8_t c) override;          // the single choke point for every line
    int available() override;
    int read() override;
    int peek() override;
    void flush() override {}
};

extern LogTee Log;
