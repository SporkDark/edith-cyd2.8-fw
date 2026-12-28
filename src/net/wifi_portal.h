// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
#include <stdint.h>

namespace wifi_portal {

// Start SoftAP ("EDITH-SETUP"), Captive DNS, and WebServer on port 80.
void begin();

// Handle DNS + HTTP requests (call frequently from loop() when in portal mode).
void poll();

// Shut down Wi-Fi AP cleanly before rebooting.
void end();

// Number of phones/laptops currently connected to the SoftAP.
int clientCount();

// True if the web UI requested Save & Reboot back to gauge mode.
bool rebootRequested();

// Returns true if beep test was requested from the web UI (consumes flag).
bool consumeBeepReq();

} // namespace wifi_portal
