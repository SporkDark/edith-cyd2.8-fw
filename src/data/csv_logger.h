// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
#if defined(EDITH_CSV_LOG)
#include <stdint.h>

namespace csv_logger {
void begin();
void tick(uint32_t nowMs);
bool sdReady();
const char *sdFile();
uint32_t rowCount();
} // namespace csv_logger

#endif // EDITH_CSV_LOG
