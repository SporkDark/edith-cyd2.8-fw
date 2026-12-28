// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Bench source: a synthetic full-throttle run through the gears so the rpm bar,
// the zones and the shift light can be checked with the ECU switched off.
// Deliberately never stored and never the default at boot — a forgotten SIM mode
// would otherwise fake "live" data on the next ride.
#include "data/source.h"
#include <stdint.h>

class SimSource : public DataSource {
public:
    const char *name() const override { return "SIM"; }
    void begin() override;
    void poll() override;
    void setScale(int rpmScale) { scale_ = rpmScale; }   // top of the simulated rev range

private:
    uint32_t startMs_ = 0;
    int      scale_   = 8000;
};
