// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// XPT2046 calibration math — linear map of a raw sensor value in [xmin, xmax]
// onto 0..res, clamped at both ends. Header-only (inlined) so the same function
// can be shared between the ESP32 driver and any host-side test.
static inline int touchCalMap(int raw, int xmin, int xmax, int res) {
    if (xmax == xmin) return 0;
    int v = (raw - xmin) * res / (xmax - xmin);
    if (v < 0) v = 0;
    if (v > res) v = res;
    return v;
}
