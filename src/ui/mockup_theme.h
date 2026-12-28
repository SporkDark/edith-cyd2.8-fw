// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// The 8 palettes of mockup v3 (F:/CYD/mockup/index.html). RGB888 — convert with rgb565().
// Names and roles match the mockup exactly, so a screenshot of the firmware and a
// screenshot of the mockup can be compared cell by cell.
#include <stdint.h>

#define MK_THEME_COUNT 10

struct MkTheme {
    const char *name;
    uint32_t bg;         // page background
    uint32_t panel;      // card / panel fill
    uint32_t frame;      // bar frame fill
    uint32_t frameLine;  // bar frame outline
    uint32_t barIn;      // trough inside the rpm bar
    uint32_t line;       // generic outline
    uint32_t txt;        // primary text
    uint32_t lab;        // labels
    uint32_t acc;        // accent
    uint32_t onAcc;      // text on an accent-filled chip
    uint32_t seg;        // rpm segments, normal
    uint32_t segMid;     // rpm segments, mid zone
    uint32_t warn;
    uint32_t bad;
    uint32_t track;      // unlit track
    uint32_t dot;        // inactive nav dot
    uint32_t shiftFill;  // shift-flash fill
    uint32_t shiftTxt;   // text on the shift-flash fill
    uint32_t dimV;       // dimmed value (stale)
    bool     glow;       // use the glow treatment on hero readouts
    uint8_t  lw;         // default outline width
    uint32_t cardLines[6]; // optional per-card outline colors (0 = use line)
    bool     valOutline;   // white numeric values with black outline (Daylight / Custom)
    uint32_t cardBgs[6];   // optional per-card fill colors (0 = use panel)
};

extern const MkTheme MK_THEMES[MK_THEME_COUNT];

// Index order follows the mockup: cyber, day, candy, gt, carbon, synth, race, acid.
#define MK_THEME_CYBER  0
#define MK_THEME_DAY    1
#define MK_THEME_CANDY  2
#define MK_THEME_GT     3
#define MK_THEME_CARBON 4
#define MK_THEME_SYNTH  5
#define MK_THEME_RACE   6
#define MK_THEME_ACID   7
#define MK_THEME_TILES  8
#define MK_THEME_NIGHT  9
