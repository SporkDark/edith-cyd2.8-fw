// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
﻿#include "ui/mockup_ui.h"
#if !defined(EDITH_OPEN_BUILD)
#include "ui/pixel_skins.h"
#endif
#if !defined(EDITH_DEMO_BUILD) && !defined(EDITH_OPEN_BUILD)
#include "ui/r34_assets.h"
#include "ui/gt7_skins.h"
#endif
#if defined(EDITH_OPEN_BUILD)
static inline bool edithIsProUnlocked() { return false; }
#else
#include "hw/license_check.h"
#endif
#ifdef EDITH_NK_VER
#include "ui/nk_logo_bmp.h"
#endif
#ifdef EDITH_NUI_VER
#include "ui/nui_logo_bmp.h"
#endif
#include "fonts/font_bold.h"
#include "fonts/font_dash_speed.h"
#include "fonts/font_gear.h"
#include "fonts/font_label.h"
#include "fonts/font_logo.h"
#include "fonts/font_num18.h"
#include "fonts/font_num28.h"
#include "fonts/font_num40.h"
#include "fonts/font_rpm.h"
#include "fonts/font_small.h"
#include <Preferences.h>
#include <LittleFS.h>
#include <qrcode.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef HAS_LDR
#define HAS_LDR 1
#endif

namespace {

struct ParamMeta {
    const char *name;
    const char *unit;
    const char *pid;
    float minV, maxV;
    uint8_t dec;
    bool hasWarn, hasBad, hasLowWarn, hasLow, bar;
    float warnV, badV, lowWarnV, lowV;
};

static const ParamMeta kMeta[MKP_COUNT] = {
    { "SPEED",    "KM/H",      "010D",      0,    220,  0, false, false, false, false, false, 0,    0,    0,    0    },
    { "RPM",      "RPM",       "010C",      0,    8000, 0, false, false, false, false, false, 0,    0,    0,    0    },
    { "WATER",    "C",         "0105",      40,   130,  0, true,  false, false, false, true,  100,  0,    0,    0    },
    { "AIR IN",   "C",         "010F",      0,    80,   0, true,  true,  false, false, false, 50,   60,   0,    0    },
    { "OIL",      "C",         "015C",      40,   150,  0, true,  true,  false, false, true,  120,  130,  0,    0    },
    { "AMBIENT",  "C",         "0146",     -10,   50,   0, false, false, false, false, false, 0,    0,    0,    0    },
    { "BATT",     "V",         "ATRV",      10,   16,   1, true,  true,  true,  false, false, 14.8f,15.2f,12.4f, 0    },
    { "THROTTLE", "%",         "0111",      0,    100,  0, false, false, false, false, true,  0,    0,    0,    0    },
    { "LOAD",     "%",         "0104",      0,    100,  0, true,  true,  false, false, true,  85,   95,   0,    0    },
    { "MAP",      "kPa",       "010B",      0,    250,  0, false, false, false, false, false, 0,    0,    0,    0    },
    { "BOOST",    "bar",       "010B-0133",-0.8f, 1.8f, 2, true,  true,  false, false, true,  1.2f, 1.5f, 0,    0    },
    { "MAF",      "g/s",       "0110",      0,    120,  1, false, false, false, false, false, 0,    0,    0,    0    },
    { "TIMING",   "deg",       "010E",     -10,   45,   1, false, false, false, false, false, 0,    0,    0,    0    },
    { "ECO",      "km/L",      "FUEL",      0,    30,   1, false, false, false, false, true,  0,    0,    0,    0    },
    { "AFR",      ":1",        "0124/0114", 10.0f,20.0f,1, true,  true,  true,  true,  false, 15.8f,16.5f,11.5f,10.8f},
    { "GEAR",     "",          "EST",       0,    6,    0, false, false, false, false, false, 0,    0,    0,    0    },
    { "HV SOC",   "%",         "HYB",       0,    100,  0, false, false, true,  true,  true,  0,    0,    35,   20   },
    { "HV KW",    "kW",        "HYB",      -30,   50,   1, true,  false, false, false, true,  35,   0,    0,    0    },
    { "HV dV",    "V",         "HYB",       0,    1.0f, 2, true,  true,  false, false, false, 0.30f,0.50f,0,    0    },
    { "DPF SOOT", "g",         "DPF",       0,    40,   1, true,  true,  false, false, true,  22,   30,   0,    0    },
    { "DPF P",    "mbar",      "DPF",       0,    150,  0, true,  true,  false, false, true,  40,   80,   0,    0    },
    { "DPF TMP",  "C",         "DPF",       100,  650,  0, true,  true,  false, false, true,  450,  520,  0,    0    },
    { "IC TEMP",  "C",         "0177",      0,    120,  0, true,  true,  false, false, true,  65,   85,   0,    0    },
    { "ATF TMP",  "C",         "7E1:ATF",   20,   140,  0, true,  true,  false, false, true,  105,  120,  0,    0    },
    { "FUEL",     "%",         "012F",      0,    100,  0, false, false, true,  true,  true,  0,    0,    20,   10   },
    { "RANGE",    "KM",        "012F*ECO",  0,    700,  0, false, false, true,  true,  true,  0,    0,    80,   40   },
};

static const uint32_t kCustCols[18] = {
    0x00f0ff, 0x38bdf8, 0x0066ff, 0x2dd4bf, 0x00e676, 0x6dff5c,
    0xa6ff00, 0xffe600, 0xffb000, 0xff7b00, 0xff2a3b, 0xff2e63,
    0xff4fd8, 0xe040fb, 0xb47aff, 0x7c4dff, 0xffffff, 0x94a3b8
};

static const uint32_t kTileCols[18] = {
    0x0052cc, 0x00875a, 0xae186e, 0x5243aa, 0xde350b, 0x0891b2,
    0x1d4ed8, 0x0e7c5b, 0xb91c1c, 0xc2410c, 0xa16207, 0x4d7c0f,
    0x6b2d90, 0x9d174d, 0x0f766e, 0x3730a3, 0x334155, 0x1b263b
};

static const uint32_t kCustShifts[6] = {
    0x7a0c3e, 0x561424, 0x7a2e00, 0x144a2a, 0x2a1460, 0xd0101c
};
static const char *const kShiftNames[6] = { "SEG", "DOT", "F1 CTR", "SWEEP", "CHASE", "COUNT" };

static inline float clampf(float v, float a, float b) {
    return v < a ? a : (v > b ? b : v);
}
static inline int clampi(int v, int a, int b) {
    return v < a ? a : (v > b ? b : v);
}
static inline bool isTempParam(int p) {
    return p == MKP_COOL || p == MKP_IAT || p == MKP_OIL || p == MKP_AMB ||
           p == MKP_DPF_TMP || p == MKP_CACT || p == MKP_ATF;
}
static inline float cToF(float c) {
    return c * 1.8f + 32.0f;
}
static inline bool warmTempState(const MkView &v, bool &isOil, float &tempC) {
    bool hasC = v.has[MKP_COOL];
    bool hasO = v.has[MKP_OIL];
    if (!hasC && !hasO) return false;
    if (hasO && (!hasC || v.val[MKP_OIL] < v.val[MKP_COOL])) {
        isOil = true;
        tempC = v.val[MKP_OIL];
    } else {
        isOil = false;
        tempC = v.val[MKP_COOL];
    }
    return true;
}
static inline bool isLightTheme(const MkTheme &th) {
    uint32_t r = (th.bg >> 16) & 0xff;
    uint32_t g = (th.bg >> 8) & 0xff;
    uint32_t b = th.bg & 0xff;
    return (r + g + b) > 384;
}
static bool inBox(int x, int y, int bx, int by, int bw, int bh) {
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void fmtVal(char *buf, size_t cap, float v, uint8_t dec) {
    if (dec == 0) snprintf(buf, cap, "%d", (int)lroundf(v));
    else if (dec == 1) snprintf(buf, cap, "%.1f", (double)v);
    else snprintf(buf, cap, "%.2f", (double)v);
}

static void drawValText(Canvas &cv, const GaugeFont &f, int x, int y, const char *s,
                        const MkTheme &th, uint32_t col, TextAlign align,
                        bool tabular = false, bool forceOutline = false) {
    if (th.valOutline || forceOutline) {
        const uint32_t fc = forceOutline ? col : ((col == th.bad || col == th.warn) ? col : 0xffffff);
        const uint16_t blk = rgb565(0x000000);
        cv.text(f, x - 1, y,     s, blk, align, 0, tabular);
        cv.text(f, x + 1, y,     s, blk, align, 0, tabular);
        cv.text(f, x,     y - 1, s, blk, align, 0, tabular);
        cv.text(f, x,     y + 1, s, blk, align, 0, tabular);
        cv.text(f, x,     y,     s, rgb565(fc), align, 0, tabular);
    } else {
        cv.text(f, x, y, s, rgb565(col), align, 0, tabular);
    }
}

static void drawBox(Canvas &cv, int x, int y, int w, int h, uint32_t fill, uint32_t stroke, int lw, bool hasFill = true, bool hasStroke = true) {
    if (!cv.hit(x, y, w, h)) return;
    if (hasFill) cv.fillRect(x, y, w, h, rgb565(fill));
    if (hasStroke && lw > 0) cv.strokeRect(x, y, w, h, rgb565(stroke), lw);
}

static void fillRoundBox(Canvas &cv, int x, int y, int w, int h, int r, uint16_t col) {
    if (w <= 0 || h <= 0 || !cv.hit(x, y, w, h)) return;
    if (r < 0) r = 0;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    int yMin = (y > cv.y0) ? y : cv.y0;
    int yMax = (y + h < cv.y0 + cv.h) ? (y + h) : (cv.y0 + cv.h);
    if (yMin >= yMax) return;
    int topEnd = y + r;
    int botStart = y + h - r;
    for (int row = yMin; row < topEnd && row < yMax; row++) {
        float dy = (float)(y + r) - ((float)row + 0.5f);
        float dx = sqrtf(fmaxf(0.0f, (float)(r * r) - dy * dy));
        cv.hspan((float)(x + r) - dx, (float)(x + w - r) + dx, row, col);
    }
    int midTop = (yMin > topEnd) ? yMin : topEnd;
    int midBot = (yMax < botStart) ? yMax : botStart;
    if (midTop < midBot) {
        cv.fillRect(x, midTop, w, midBot - midTop, col);
    }
    int bStart = (yMin > botStart) ? yMin : botStart;
    for (int row = bStart; row < yMax; row++) {
        float dy = ((float)row + 0.5f) - (float)(y + h - r);
        float dx = sqrtf(fmaxf(0.0f, (float)(r * r) - dy * dy));
        cv.hspan((float)(x + r) - dx, (float)(x + w - r) + dx, row, col);
    }
}

static void drawThickArc(Canvas &cv, float cx, float cy, float rad, float halfThick,
                         float a0, float a1, int steps, uint16_t col) {
    int pad = (int)ceilf(rad + halfThick + 2.0f);
    if (!cv.hit((int)cx - pad, (int)cy - pad, pad * 2, pad * 2)) return;
    if (steps < 1) steps = 1;
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / (float)steps;
        float ang = a0 + (a1 - a0) * t;
        cv.fillCircle(cx + cosf(ang) * rad, cy + sinf(ang) * rad, halfThick, col);
    }
}

static void blitRleSkin(Canvas &cv, const uint16_t *pal, const uint16_t *rowOff, const uint8_t *rle, int maxH = 218) {
    if (!cv.px || cv.y0 >= maxH) return;
    int yStart = (cv.y0 < 0) ? 0 : cv.y0;
    int yEnd = (cv.y0 + cv.h < maxH) ? (cv.y0 + cv.h) : maxH;
    int clipL = cv.clipX0 < 0 ? 0 : cv.clipX0;
    int clipR = cv.clipX1 > cv.w ? cv.w : cv.clipX1;
    if (clipL >= clipR) return;
    uint16_t pCache[32];
    for (int i = 0; i < 32; i++) pCache[i] = pgm_read_word(pal + i);
    for (int sy = yStart; sy < yEnd; sy++) {
        uint16_t *dstRow = cv.px + (sy - cv.y0) * cv.w;
        uint16_t off = pgm_read_word(rowOff + sy);
        int lx = 0;
        while (lx < 320) {
            uint8_t cnt = pgm_read_byte(rle + off++);
            uint8_t idx = pgm_read_byte(rle + off++) & 31;
            uint16_t col = pCache[idx];
            int sx0 = lx - cv.x0;
            int sx1 = sx0 + (int)cnt;
            if (sx0 < clipL) sx0 = clipL;
            if (sx1 > clipR) sx1 = clipR;
            for (int sx = sx0; sx < sx1; sx++) dstRow[sx] = col;
            lx += (int)cnt;
        }
    }
}

static void drawPixelHeart(Canvas &cv, int cx, int cy, uint16_t col) {
    if (!cv.hit(cx - 5, cy - 4, 11, 10)) return;
    cv.fillRect(cx - 4, cy - 3, 3, 2, col);
    cv.fillRect(cx + 1, cy - 3, 3, 2, col);
    cv.fillRect(cx - 5, cy - 1, 10, 2, col);
    cv.fillRect(cx - 4, cy + 1, 8, 2, col);
    cv.fillRect(cx - 2, cy + 3, 4, 2, col);
    cv.fillRect(cx - 1, cy + 5, 2, 1, col);
}

} // namespace

void MockupUI::begin() {
    ai_.reset();
    svc_.begin();
    customTheme_ = MK_THEMES[MK_THEME_CANDY];
    customTheme_.name = "CUSTOM";
    autoLight_ = 0;
    if (LittleFS.begin(true)) {
        File lf = LittleFS.open("/boot_logo.bin", "r");
        if (lf && lf.size() == (size_t)(320 * 240 * 2)) {
            hasCustomLogo_ = true;
        }
        if (lf) lf.close();
    }

    Preferences p;
    if (p.begin("mkui", true)) {
        theme_      = p.getUChar("theme", MK_THEME_TILES);
        if (theme_ > MK_THEME_COUNT) theme_ = MK_THEME_TILES;
        shiftStyle_ = p.getUChar("shst", MK_SHIFT_SEG) % 6;
        if (p.isKey("autolt")) autoLight_ = p.getUChar("autolt", autoLight_) % 3;
        else if (p.isKey("autoday")) autoLight_ = p.getBool("autoday", false) ? 2 : 0;
        aiAlert_    = p.getBool("ai_on", true);
        autoClrP0420_ = p.getBool("ac0420", false);
        idlePet_    = p.getBool("idlepet", false);
        flip180_    = p.getBool("flip180", false);
        autoGear_   = p.getBool("autogr", true);
        hvProfile_  = p.getUChar("hvprof", HV_PROF_AUTO) % HV_PROF_COUNT;
        dpfProfile_ = DPF_PROF_AUTO;
        mph_        = p.getBool("mph", false);
        fahr_       = p.getBool("fahr", false);
        boostPsi_   = p.getBool("psi", false);
        econL100_   = p.getBool("l100", false);
        warmGuard_  = p.getBool("warm_on", true);
        warmTargetC_= clampi(p.getInt("warm_c", 75), 65, 90);
        int wr      = p.getInt("warm_rpm", 3500);
        coldRevRpm_ = (wr == 0) ? 0 : clampi(wr, 2500, 4500);
        driveUi_    = p.getUChar("drvu", 1) % 10;
        gearUi_     = p.getUChar("gearui", MK_GEAR_BOX) % 3;
#if defined(EDITH_MOTO_BUILD)
        shiftRpm_   = clampi(p.getInt("shrpm", 9500), 3000, 14000);
        int rs      = p.getInt("rpmmax", 10000);
        rpmScale_   = (rs == 10000 || rs == 12000 || rs == 14000) ? rs : 10000;
        if (!edithIsProUnlocked()) {
            autoClrP0420_ = false;
            idlePet_    = false;
            driveUi_    = (driveUi_ == 1) ? 1 : 0;
            rpmScale_   = 10000;
            if (theme_ >= MK_THEME_COUNT) theme_ = MK_THEME_TILES;
        }
#else
        shiftRpm_   = clampi(p.getInt("shrpm", 6500), 2000, 7500);
        int rs      = p.getInt("rpmmax", 6000);
        rpmScale_   = (rs == 5000 || rs == 8000) ? rs : 6000;
        if (!edithIsProUnlocked()) {
            autoClrP0420_ = false;
            idlePet_    = false;
            driveUi_    = (driveUi_ == 1) ? 1 : 0;
            rpmScale_   = 6000;
            if (theme_ >= MK_THEME_COUNT) theme_ = MK_THEME_TILES;
        }
#endif
        alertTemp_  = clampi(p.getInt("alrt", 110), 95, 130);
        lowVolt_    = p.isKey("lowv") ? p.getFloat("lowv", 12.0f) : 12.0f;
        brightness_ = clampi(p.getInt("bright", 100), 10, 100);
        liveBl_     = brightness_;
        tankL_      = clampi(p.getInt("tank_l", 43), 20, 120);
        float lk    = p.isKey("avgkml") ? p.getFloat("avgkml", 12.0f) : 12.0f;
        if (lk >= 3.0f && lk <= 40.0f) longAvgKml_ = lk;
        int gCfg    = p.getInt("gears", 6);
        gears_      = (gCfg == 5 || gCfg == 7) ? gCfg : 6;
        for (int i = 0; i < 6; i++) {
            char k[8]; snprintf(k, sizeof k, "c%d", i);
            uint8_t c = p.getUChar(k, cards_[i]);
            if (c < MKP_COUNT) cards_[i] = c;
        }
        for (int i = 0; i < 7; i++) {
            char k[8]; snprintf(k, sizeof k, "gr%d", i);
            if (p.isKey(k)) ratios_[i] = p.getFloat(k, ratios_[i]);
            snprintf(k, sizeof k, "gl%d", i);
            learned_[i] = p.getUChar(k, 0);
        }
        if (p.isKey("ct_bg")) {
            customTheme_.bg        = p.getUInt("ct_bg", customTheme_.bg);
            customTheme_.panel     = p.getUInt("ct_pan", customTheme_.panel);
            customTheme_.frame     = p.getUInt("ct_frm", customTheme_.frame);
            customTheme_.frameLine = p.getUInt("ct_fln", customTheme_.frameLine);
            customTheme_.barIn     = p.getUInt("ct_bin", customTheme_.barIn);
            customTheme_.line      = p.getUInt("ct_lin", customTheme_.line);
            customTheme_.txt       = p.getUInt("ct_txt", customTheme_.txt);
            customTheme_.lab       = p.getUInt("ct_lab", customTheme_.lab);
            customTheme_.acc       = p.getUInt("ct_acc", customTheme_.acc);
            customTheme_.onAcc     = p.getUInt("ct_ona", customTheme_.onAcc);
            customTheme_.seg       = p.getUInt("ct_seg", customTheme_.seg);
            customTheme_.segMid    = p.getUInt("ct_sm",  customTheme_.segMid);
            customTheme_.warn      = p.getUInt("ct_wrn", customTheme_.warn);
            customTheme_.bad       = p.getUInt("ct_bad", customTheme_.bad);
            customTheme_.track     = p.getUInt("ct_trk", customTheme_.track);
            customTheme_.dot       = p.getUInt("ct_dot", customTheme_.dot);
            customTheme_.shiftFill = p.getUInt("ct_shf", customTheme_.shiftFill);
            customTheme_.dimV      = p.getUInt("ct_dim", customTheme_.dimV);
            customTheme_.glow      = p.getBool("ct_glw", customTheme_.glow);
            customTheme_.lw        = p.getUChar("ct_lw", customTheme_.lw);
            customTheme_.valOutline= p.getBool("ct_out", customTheme_.valOutline);
            for (int i = 0; i < 6; i++) {
                char k[10]; snprintf(k, sizeof k, "ct_cl%d", i);
                customTheme_.cardLines[i] = p.getUInt(k, customTheme_.cardLines[i]);
                snprintf(k, sizeof k, "ct_cb%d", i);
                customTheme_.cardBgs[i]   = p.getUInt(k, customTheme_.cardBgs[i]);
            }
        }
        uint32_t b100 = p.getUInt("best100", 0);
        if (b100 <= 99990) savedBest100Ms_ = b100;
        dragBest100Ms_ = savedBest100Ms_;
        float cv = p.isKey("crank_v") ? p.getFloat("crank_v", 0.0f) : 0.0f;
        if (cv > 5.0f && cv < 20.0f) {
            savedCrankVolt_ = cv;
            ai_.setSavedCrank(savedCrankVolt_);
        }
        p.end();
    }
}

void MockupUI::saveCustomTheme() {
    Preferences p;
    if (!p.begin("mkui", false)) return;
    p.putUInt("ct_bg",  customTheme_.bg);
    p.putUInt("ct_pan", customTheme_.panel);
    p.putUInt("ct_frm", customTheme_.frame);
    p.putUInt("ct_fln", customTheme_.frameLine);
    p.putUInt("ct_bin", customTheme_.barIn);
    p.putUInt("ct_lin", customTheme_.line);
    p.putUInt("ct_txt", customTheme_.txt);
    p.putUInt("ct_lab", customTheme_.lab);
    p.putUInt("ct_acc", customTheme_.acc);
    p.putUInt("ct_ona", customTheme_.onAcc);
    p.putUInt("ct_seg", customTheme_.seg);
    p.putUInt("ct_sm",  customTheme_.segMid);
    p.putUInt("ct_wrn", customTheme_.warn);
    p.putUInt("ct_bad", customTheme_.bad);
    p.putUInt("ct_trk", customTheme_.track);
    p.putUInt("ct_dot", customTheme_.dot);
    p.putUInt("ct_shf", customTheme_.shiftFill);
    p.putUInt("ct_dim", customTheme_.dimV);
    p.putBool("ct_glw", customTheme_.glow);
    p.putUChar("ct_lw", customTheme_.lw);
    p.putBool("ct_out", customTheme_.valOutline);
    for (int i = 0; i < 6; i++) {
        char k[10]; snprintf(k, sizeof k, "ct_cl%d", i);
        p.putUInt(k, customTheme_.cardLines[i]);
        snprintf(k, sizeof k, "ct_cb%d", i);
        p.putUInt(k, customTheme_.cardBgs[i]);
    }
    p.end();
}

const MkTheme &MockupUI::T() const {
    if (autoLight_ == 2 && dayActive_) return MK_THEMES[MK_THEME_DAY];
    if (theme_ >= MK_THEME_COUNT) return customTheme_;
    return MK_THEMES[theme_];
}

void MockupUI::setThemeIdx(uint8_t t) {
    if (t > MK_THEME_COUNT) t = 0;
    theme_ = t;
    Preferences p;
    if (p.begin("mkui", false)) { p.putUChar("theme", theme_); p.end(); }
}

void MockupUI::setShiftStyle(uint8_t s) {
    shiftStyle_ = s % 6;
    Preferences p;
    if (p.begin("mkui", false)) { p.putUChar("shst", shiftStyle_); p.end(); }
}

void MockupUI::setAutoLight(uint8_t mode) {
    autoLight_ = mode % 3;
    Preferences p;
    if (p.begin("mkui", false)) { p.putUChar("autolt", autoLight_); p.end(); }
}

void MockupUI::setFlip180(bool flip) {
    if (flip180_ == flip) return;
    flip180_ = flip;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("flip180", flip180_); p.end(); }
}

void MockupUI::setAmbient(int pct) {
    ambient_ = clampi(pct, 0, 100);
    if (!dayActive_ && ambient_ >= 75) dayActive_ = true;
    else if (dayActive_ && ambient_ <= 50) dayActive_ = false;
}

void MockupUI::setUnitsMph(bool mph) {
    if (mph_ == mph) return;
    mph_ = mph;
    resetDrag();
    dragBest100Ms_ = mph_ ? 0 : savedBest100Ms_;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("mph", mph_); p.end(); }
}

void MockupUI::setTempFahr(bool fahr) {
    if (fahr_ == fahr) return;
    fahr_ = fahr;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("fahr", fahr_); p.end(); }
}

void MockupUI::setBoostPsi(bool psi) {
    if (boostPsi_ == psi) return;
    boostPsi_ = psi;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("psi", boostPsi_); p.end(); }
}

void MockupUI::setEconL100(bool l100) {
    if (econL100_ == l100) return;
    econL100_ = l100;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("l100", econL100_); p.end(); }
}

void MockupUI::setGearUi(uint8_t g) {
    gearUi_ = g % 3;
    Preferences p;
    if (p.begin("mkui", false)) { p.putUChar("gearui", gearUi_); p.end(); }
}

void MockupUI::setShiftRpm(int r) {
    shiftRpm_ = clampi(r, 2000, 7500);
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("shrpm", shiftRpm_); p.end(); }
}

void MockupUI::setRpmScale(int r) {
#if defined(EDITH_MOTO_BUILD)
    rpmScale_ = (r == 10000 || r == 12000 || r == 14000) ? r : 10000;
#else
    rpmScale_ = (r == 5000 || r == 8000) ? r : 6000;
#endif
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("rpmmax", rpmScale_); p.end(); }
}

void MockupUI::setAlertTemp(int cVal) {
    alertTemp_ = clampi(cVal, 95, 130);
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("alrt", alertTemp_); p.end(); }
}

void MockupUI::setLowVolt(float v) {
    lowVolt_ = clampf(v, 10.5f, 13.0f);
    Preferences p;
    if (p.begin("mkui", false)) { p.putFloat("lowv", lowVolt_); p.end(); }
}

void MockupUI::setBrightness(int pct) {
    brightness_ = clampi(pct, 10, 100);
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("bright", brightness_); p.end(); }
}

void MockupUI::cycleTankLiters() {
    static const int kTanks[] = { 35, 40, 43, 45, 50, 55, 60, 65, 70, 75, 80 };
    static constexpr int kN = (int)(sizeof kTanks / sizeof kTanks[0]);
    int next = kTanks[0];
    for (int i = 0; i < kN; i++) {
        if (kTanks[i] > tankL_) { next = kTanks[i]; break; }
    }
    tankL_ = next;
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("tank_l", tankL_); p.end(); }
}

float MockupUI::avgKmlForRange() const {
    float cur = ai_.tripAvgKml();
    return (cur > 1.0f && ai_.tripDistKm() >= 0.5f) ? cur : longAvgKml_;
}

void MockupUI::setGearCount(int n) {
    gears_ = (n == 5 || n == 7) ? n : 6;
    Preferences p;
    if (p.begin("mkui", false)) { p.putInt("gears", gears_); p.end(); }
}

void MockupUI::setSimMode(bool on) {
    if (simMode_ == on) return;
    simMode_ = on;
    resetDrag();
    dragBest100Ms_ = savedBest100Ms_;
    if (!on) {
        ai_.setSavedCrank(savedCrankVolt_);
    }
}

void MockupUI::resetSession() {
    ai_.reset();
    ai_.setSavedCrank(savedCrankVolt_);
    histLen_ = 0;
    maxSpeed_ = 0;
    peakRpm_ = 0;
    peakAt_ = 0;
    ackUntil_ = 0;
    dtcConfirm_ = false;
    p0420ClearedTrip_ = false;
    p0420AutoCleared_ = false;
    lastAutoScanMs_ = 0;
    stoppedSinceMs_ = 0;
    dragClearTapMs_ = 0;
    idleStopSinceMs_ = 0;
    warmSeenCold_ = false;
    warmNotified_ = false;
    if (page_ != MK_PAGE_MOCHI) autoMochiActive_ = false;
    resetDrag();
}

void MockupUI::setIdlePet(bool on) {
    idlePet_ = on;
    if (!idlePet_) {
        idleStopSinceMs_ = 0;
        autoMochiActive_ = false;
    }
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("idlepet", idlePet_); p.end(); }
}

void MockupUI::setDriveUi(uint8_t d) {
    driveUi_ = edithIsProUnlocked() ? (d % 10) : (d & 1);
    Preferences p;
    if (p.begin("mkui", false)) { p.putUChar("drvu", driveUi_); p.end(); }
}

void MockupUI::setAiAlert(bool on) {
    aiAlert_ = on;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("ai_on", aiAlert_); p.end(); }
}

void MockupUI::setAutoClrP0420(bool on) {
    autoClrP0420_ = on;
    if (on) p0420ClearedTrip_ = false;
    Preferences p;
    if (p.begin("mkui", false)) { p.putBool("ac0420", autoClrP0420_); p.end(); }
}

void MockupUI::setDtcList(const char codes[][8], int count) {
    dtcListCount_ = clampi(count, 0, 6);
    for (int i = 0; i < dtcListCount_; i++) {
        strlcpy(dtcCodes_[i], codes[i], sizeof(dtcCodes_[i]));
    }
    if (autoClrP0420_ && !p0420ClearedTrip_ && lastStopped_ && dtcListCount_ > 0) {
        bool onlyP0420 = true;
        for (int i = 0; i < dtcListCount_; i++) {
            if (strcmp(dtcCodes_[i], "P0420") != 0) { onlyP0420 = false; break; }
        }
        p0420ClearedTrip_ = true;
        if (onlyP0420) {
            dtcClearReq_ = true;
            p0420AutoCleared_ = true;
        }
    }
}

bool MockupUI::wantsBgHv() const {
    if (page_ == MK_PAGE_DATA && dataPage_ == 1) return true;
    for (int i = 0; i < 6; i++) {
        if (cards_[i] >= MKP_HV_SOC && cards_[i] <= MKP_HV_DV) return true;
    }
    return false;
}

bool MockupUI::wantsBgDpf() const {
    if (page_ == MK_PAGE_DATA && dataPage_ == 1) return true;
    for (int i = 0; i < 6; i++) {
        if (cards_[i] >= MKP_DPF_SOOT && cards_[i] <= MKP_DPF_TMP) return true;
    }
    return false;
}

bool MockupUI::wantsBgAtf() const {
    if (page_ == MK_PAGE_DATA && dataPage_ == 1) return true;
    for (int i = 0; i < 6; i++) {
        if (cards_[i] == MKP_ATF) return true;
    }
    return false;
}

void MockupUI::toast(const char *msg, uint32_t nowMs) {
    strlcpy(toast_, msg, sizeof toast_);
    toastUntil_ = nowMs + 1800;
}

float MockupUI::paramValue(const MkView &v, int p) const {
    if (p < 0 || p >= MKP_COUNT) return 0;
    if (p == MKP_GEAR) return (float)v.gear;
    float val = v.val[p];
    if (p == MKP_SPEED && mph_) val *= 0.621371f;
    else if (p == MKP_RANGE && mph_) val *= 0.621371f;
    else if (p == MKP_FUEL && !v.fuelIsIdleLph) {
        if (mph_) val *= 2.35215f;
        else if (econL100_) val = (val > 0.5f) ? clampf(100.0f / val, 0.0f, 99.9f) : 99.9f;
    }
    else if (p == MKP_BOOST && boostPsi_) val *= 14.5038f;
    else if (fahr_ && isTempParam(p)) val = cToF(val);
    return val;
}

uint8_t MockupUI::paramDec(int p) const {
    if (p < 0 || p >= MKP_COUNT) return 0;
    if (p == MKP_BOOST && boostPsi_) return 1;
    return kMeta[p].dec;
}

const char *MockupUI::paramName(int p) const {
    return (p >= 0 && p < MKP_COUNT) ? kMeta[p].name : "";
}

const char *MockupUI::paramUnit(int p) const {
    if (p == MKP_SPEED) return mph_ ? "MPH" : "KM/H";
    if (p == MKP_RANGE) return mph_ ? "MI" : "KM";
    if (p == MKP_FUEL) return fuelIdleLph_ ? "L/h" : (mph_ ? "MPG" : (econL100_ ? "L/100" : "km/L"));
    if (p == MKP_BOOST) return boostPsi_ ? "PSI" : "bar";
    if (isTempParam(p)) return fahr_ ? "F" : "C";
    return (p >= 0 && p < MKP_COUNT) ? kMeta[p].unit : "";
}

const char *MockupUI::paramPid(int p) const {
    return (p >= 0 && p < MKP_COUNT) ? kMeta[p].pid : "";
}

uint32_t MockupUI::paramColor(const MkView &v, int p, float val) const {
    const MkTheme &th = T();
    if (v.stale) return th.dimV;
    if (p == MKP_RPM) {
        if (val >= shiftRpm_) return th.bad;
        if (val >= shiftRpm_ - 1500) return th.warn;
        return th.txt;
    }
    if (p == MKP_GEAR) {
        return (v.gear >= 1 && v.rpm >= shiftRpm_) ? th.bad : th.acc;
    }
    const float checkVal = ((fahr_ && isTempParam(p)) || (mph_ && p == MKP_RANGE) || (boostPsi_ && p == MKP_BOOST)) ? v.val[p] : val;
    const ParamMeta &m = kMeta[p];
    float badV = (p == MKP_COOL) ? (float)alertTemp_ : m.badV;
    bool hasBad = (p == MKP_COOL) ? true : m.hasBad;
    float lowV = (p == MKP_BATT) ? lowVolt_ : m.lowV;
    bool hasLow = (p == MKP_BATT) ? true : m.hasLow;

    if (hasBad && checkVal >= badV) return th.bad;
    if (hasLow && checkVal < lowV) return th.bad;
    if (m.hasWarn && checkVal >= m.warnV) return th.warn;
    if (m.hasLowWarn && checkVal < m.lowWarnV) return th.warn;
    return th.txt;
}

void MockupUI::pushHistory(const MkView &v, uint32_t nowMs) {
    if (nowMs - lastHist_ < 250) return;
    lastHist_ = nowMs;
    if (histLen_ < HIST_N) {
        hist_[histLen_++] = { (float)v.rpm, (float)v.speed, v.val[MKP_THR] };
    } else {
        memmove(&hist_[0], &hist_[1], sizeof(Hist) * (HIST_N - 1));
        hist_[HIST_N - 1] = { (float)v.rpm, (float)v.speed, v.val[MKP_THR] };
    }
    if (!v.stale) {
        if (v.rpm > peakRpm_) { peakRpm_ = (float)v.rpm; peakAt_ = nowMs; }
        else if (nowMs - peakAt_ > 1500) peakRpm_ = fmaxf((float)v.rpm, peakRpm_ - 600.0f);
        if (v.speed > maxSpeed_) maxSpeed_ = (float)v.speed;
    }
}

float MockupUI::stableRatio(const MkView &v, uint32_t nowMs) const {
    (void)nowMs;
    if (v.stale || v.speed < 5 || v.rpm < 900) return 0.0f;
    return (float)v.speed / (float)v.rpm * 1000.0f;
}

void MockupUI::setGear(int idx, const MkView &v, uint32_t nowMs) {
    float r = stableRatio(v, nowMs);
    if (r <= 0.1f) { toast("DRIVE STEADY FIRST", nowMs); return; }
    ratios_[idx] = r;
    learned_[idx] = 1;
    Preferences p;
    if (p.begin("mkui", false)) {
        char k[8]; snprintf(k, sizeof k, "gr%d", idx); p.putFloat(k, r);
        snprintf(k, sizeof k, "gl%d", idx); p.putUChar(k, 1);
        p.end();
    }
    char msg[24]; snprintf(msg, sizeof msg, "G%d = %.2f SAVED", idx + 1, (double)r);
    toast(msg, nowMs);
}

void MockupUI::gearLearnStep(const MkView &v, uint32_t nowMs) {
    if (!autoGear_ && !learn_) return;
    if (v.stale || v.speed < 12 || v.rpm < 1000 || v.rpm > rpmScale_) return;
    if (nowMs - gearLastSampleMs_ < 350) return;

    int dSpd = abs(v.speed - gearPrevSpd_);
    int dRpm = abs(v.rpm - gearPrevRpm_);
    gearLastSampleMs_ = nowMs;
    gearPrevSpd_ = v.speed;
    gearPrevRpm_ = v.rpm;
    if (dSpd > 2 || dRpm > 120) return; // wait for steady cruise in gear

    float r = (float)v.speed / (float)v.rpm * 1000.0f;
    if (r < 4.0f || r > 55.0f) return;

    // Nearest-cluster match within +-14% tolerance, preserving strict gear order
    int best = -1;
    float bestErr = 1e9f;
    for (int i = 0; i < gears_; i++) {
        float err = fabsf(r - ratios_[i]) / ratios_[i];
        if (err < 0.14f && err < bestErr) {
            bestErr = err;
            best = i;
        }
    }
    if (best < 0) return;

    float nextR = ratios_[best] * 0.85f + r * 0.15f;
    if (best > 0 && nextR <= ratios_[best - 1] + 1.5f) return;
    if (best < gears_ - 1 && nextR >= ratios_[best + 1] - 1.5f) return;
    ratios_[best] = nextR;
    if (learnCount_[best] < 250) learnCount_[best]++;

    if (!learned_[best] && learnCount_[best] >= 12) {
        learned_[best] = 1;
        if (!simMode_) {
            Preferences p;
            if (p.begin("mkui", false)) {
                char k[8];
                snprintf(k, sizeof k, "gr%d", best); p.putFloat(k, nextR);
                snprintf(k, sizeof k, "gl%d", best); p.putUChar(k, 1);
                p.end();
            }
        }
        char tb[28];
        snprintf(tb, sizeof tb, "AI GEAR G%d LEARNED", best + 1);
        toast(tb, nowMs);
    }
}

namespace {
void jdmPxText(Canvas &cv, const char *str, int lx, int ly, int s, uint16_t col, uint8_t align = ALIGN_LEFT, bool hiRes = false);
void jdm7SegNum(Canvas &cv, int val, int rightLx, int ly, int w, int h, int t, int gap, uint16_t colOn, uint16_t colOff, bool valid, bool hiRes = false);
}

namespace {
struct ScopedScale {
    Canvas &cv;
    bool prev;
    ScopedScale(Canvas &c, bool on) : cv(c), prev(c.scale320to480) {
        if (on) cv.scale320to480 = true;
    }
    ~ScopedScale() { cv.scale320to480 = prev; }
};
} // namespace

void MockupUI::drawBoot(Canvas &cv, const MkView &v, uint32_t nowMs) {
    ScopedScale sc(cv, is480());
    const MkTheme &th = T();
    cv.fillRect(0, 0, 320, 240, c(th.bg));

    if (hasCustomLogo_) {
        static File sLogoFile;
        if (nowMs < 1700) {
            if (!sLogoFile) sLogoFile = LittleFS.open("/boot_logo.bin", "r");
            if (sLogoFile && cv.px && cv.y0 >= 0 && cv.y0 + cv.h <= 240 && cv.w == 320) {
                sLogoFile.seek((size_t)cv.y0 * 320u * 2u);
                sLogoFile.read((uint8_t *)cv.px, (size_t)cv.h * 320u * 2u);
            }
            if (cv.hit(0, 224, 320, 12)) {
                float p = clampf((float)nowMs / 1700.0f, 0.0f, 1.0f);
                cv.fillRect(40, 228, 240, 4, c(0x111824));
                int fw = (int)(240.0f * p);
                if (fw > 0) cv.fillRect(40, 228, fw, 4, c(th.acc));
            }
            return;
        }
        if (sLogoFile) sLogoFile.close();
    }
    auto easeOut = [](float x) -> float {
        x = clampf(x, 0.0f, 1.0f);
        float inv = 1.0f - x;
        return 1.0f - inv * inv * inv;
    };
    auto easeInOut = [](float x) -> float {
        x = clampf(x, 0.0f, 1.0f);
        return (x < 0.5f) ? (4.0f * x * x * x) : (1.0f - powf(-2.0f * x + 2.0f, 3.0f) * 0.5f);
    };

#ifdef EDITH_NUI_VER
    // 4. SPRINT SPEEDLINES + seamless cross-fade into the user's actual theme (Ring / Classic / JDM80S / Apex)
    const uint32_t fadeStart = 1550;
    const uint32_t fadeDur   = 850;
    const float fadeOut = (nowMs > fadeStart) ? clampf(1.0f - (float)(nowMs - fadeStart) / (float)fadeDur, 0.0f, 1.0f) : 1.0f;
    const uint16_t bg565 = c(th.bg);

    if (nowMs > fadeStart) {
        drawDash(cv, v, nowMs);
        drawFooter(cv, v, nowMs);
        if (cv.px && fadeOut > 0.01f) {
            const int bgR = (bg565 >> 11) & 31, bgG = (bg565 >> 5) & 63, bgB = bg565 & 31;
            const int invA = (int)((1.0f - fadeOut) * 256.0f);
            const int a256 = 256 - invA;
            const int n = cv.w * cv.h;
            for (int i = 0; i < n; i++) {
                uint16_t d = cv.px[i];
                int r = ((d >> 11) * invA + bgR * a256) >> 8;
                int g = (((d >> 5) & 63) * invA + bgG * a256) >> 8;
                int b = ((d & 31) * invA + bgB * a256) >> 8;
                cv.px[i] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
    } else {
        cv.fillRect(0, 0, 320, 240, bg565);
    }

    if (fadeOut > 0.02f) {
        for (int i = 0; i < 8; i++) {
            int sp = ((int)(nowMs * (0.45f + i * 0.07f) + i * 70) % 420) - 80;
            int sy = 22 + i * 28;
            int sx = 320 - sp;
            uint16_t sc = (i % 2 == 0) ? c(0x004855) : c(0x554c00);
            if (fadeOut > 0.35f) cv.fillRect(sx, sy, 68, 2, sc);
        }
        const float zp = easeOut((float)nowMs / 700.0f);
        const float sc = 0.72f + 0.28f * zp;
        const int dw = (int)lroundf(NUI_LOGO_W * sc);
        const int dh = (int)lroundf(NUI_LOGO_H * sc);
        const int dx0 = 160 - dw / 2;
        const int dy0 = 112 - dh / 2;
        if (cv.px && dw > 0 && dh > 0) {
            const int a256 = (int)(fadeOut * 256.0f);
            const int invA = 256 - a256;
            const int y0 = cv.y0, y1 = cv.y0 + cv.h;
            const int drawY0 = (dy0 > y0) ? dy0 : y0;
            const int drawY1 = (dy0 + dh < y1) ? (dy0 + dh) : y1;
            for (int sy = drawY0; sy < drawY1; sy++) {
                uint16_t *row = cv.px + (sy - y0) * cv.w;
                int srcY = ((sy - dy0) * NUI_LOGO_H) / dh;
                const uint16_t *srcRow = kNuiLogo565 + srcY * NUI_LOGO_W;
                for (int lx = 0; lx < dw; lx++) {
                    int sx = dx0 + lx;
                    if (sx < 0 || sx >= 320) continue;
                    int srcX = (lx * NUI_LOGO_W) / dw;
                    uint16_t sp = pgm_read_word(srcRow + srcX);
                    if (sp == 0) continue;
                    if (a256 >= 250) {
                        row[sx] = sp;
                    } else {
                        uint16_t dp = row[sx];
                        int r = (((sp >> 11) & 31) * a256 + ((dp >> 11) & 31) * invA) >> 8;
                        int g = (((sp >> 5)  & 63) * a256 + ((dp >> 5)  & 63) * invA) >> 8;
                        int b = ((sp & 31)         * a256 + (dp & 31)         * invA) >> 8;
                        row[sx] = (uint16_t)((r << 11) | (g << 5) | b);
                    }
                }
            }
        }
        if (fadeOut > 0.35f) {
            float bp = easeOut((float)((int)nowMs - 250) / 1200.0f);
            cv.fillRect(45, 194, 230, 4, c(0x111827));
            int fw = clampi((int)(230.0f * bp), 0, 230);
            if (fw > 0) cv.fillRect(45, 194, fw, 4, c(0xffe600));
            cv.text(font_small, 160, 214, "GARAGE TECH - READY TO RUN", c(0x00f0ff), ALIGN_CENTER);
        }
    }
    return;
#endif

#ifdef EDITH_NK_VER
    cv.fillRect(0, 0, 320, 240, 0x0000);
    const int ix = (320 - NK_LOGO_W) / 2;
    const int iy = 14;
    if (nowMs >= 250 && cv.px) {
        const float a = (nowMs < 550) ? 0.35f : easeOut((float)(nowMs - 550) / 450.0f);
        const int y0 = cv.y0, y1 = cv.y0 + cv.h;
        const int drawY0 = (iy > y0) ? iy : y0;
        const int drawY1 = (iy + NK_LOGO_H < y1) ? (iy + NK_LOGO_H) : y1;
        for (int sy = drawY0; sy < drawY1; sy++) {
            uint16_t *row = cv.px + (sy - y0) * cv.w;
            const uint8_t *srcRow = kNkLogoA8 + (sy - iy) * NK_LOGO_W;
            for (int sx = 0; sx < NK_LOGO_W; sx++) {
                uint8_t g = pgm_read_byte(srcRow + sx);
                if (g == 0) continue;
                uint8_t v8 = (uint8_t)(g * a);
                uint16_t r5 = v8 >> 3, g6 = v8 >> 2, b5 = v8 >> 3;
                row[ix + sx] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
            }
        }
    }
    if (nowMs < 680) {
        static const int pts[5][2] = { {168, 0}, {160, 24}, {170, 42}, {156, 68}, {162, 88} };
        float bp = clampf((float)nowMs / 320.0f, 0.0f, 1.0f);
        int segs = (int)(bp * 4.0f);
        uint16_t halo = c(0x38bdf8), core = c(0xe0f2fe);
        for (int i = 0; i < segs && i < 4; i++) {
            cv.line(pts[i][0] - 1, pts[i][1], pts[i + 1][0] - 1, pts[i + 1][1], halo);
            cv.line(pts[i][0] + 1, pts[i][1], pts[i + 1][0] + 1, pts[i + 1][1], halo);
            cv.line(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], core);
        }
    }
    if (nowMs >= 320 && nowMs < 520 && cv.px) {
        float fl = (1.0f - (float)(nowMs - 320) / 200.0f) * 0.55f;
        int addR = (int)(28.0f * fl), addG = (int)(60.0f * fl), addB = (int)(31.0f * fl);
        int n = cv.w * cv.h;
        for (int i = 0; i < n; i++) {
            uint16_t p = cv.px[i];
            int r = ((p >> 11) & 31) + addR; if (r > 31) r = 31;
            int g = ((p >> 5)  & 63) + addG; if (g > 63) g = 63;
            int b = (p & 31)         + addB; if (b > 31) b = 31;
            cv.px[i] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
    if (nowMs >= 450 && cv.px) {
        float glow = clampf((float)(nowMs - 450) / 450.0f, 0.0f, 1.0f);
        const int ex[2] = { ix + (int)(NK_LOGO_W * 0.435f), ix + (int)(NK_LOGO_W * 0.575f) };
        const int ey = iy + (int)(NK_LOGO_H * 0.47f);
        const int R = 11, R2 = R * R;
        for (int e = 0; e < 2; e++) {
            for (int dy = -R; dy <= R; dy++) {
                int sy = ey + dy;
                if (sy < cv.y0 || sy >= cv.y0 + cv.h) continue;
                uint16_t *row = cv.px + (sy - cv.y0) * cv.w;
                for (int dx = -R; dx <= R; dx++) {
                    int d2 = dx * dx + dy * dy;
                    if (d2 > R2) continue;
                    int sx = ex[e] + dx;
                    if (sx < 0 || sx >= 320) continue;
                    float fall = 1.0f - sqrtf((float)d2) / (float)R;
                    float k = fall * fall * glow;
                    uint16_t p = row[sx];
                    int r = ((p >> 11) & 31) + (int)(22.0f * k); if (r > 31) r = 31;
                    int g = ((p >> 5)  & 63) + (int)(56.0f * k); if (g > 63) g = 63;
                    int b = (p & 31)         + (int)(31.0f * k); if (b > 31) b = 31;
                    row[sx] = (uint16_t)((r << 11) | (g << 5) | b);
                }
            }
        }
    }
    {
        float bp = easeOut((float)((int)nowMs - 550) / 1650.0f);
        cv.fillRect(40, 204, 240, 5, c(0x0c192c));
        int fw = clampi((int)(240.0f * bp), 0, 240);
        if (fw > 0) cv.fillRect(40, 204, fw, 5, c(0x38bdf8));
        cv.text(font_small, 160, 224, "NK VER - HIGH VOLTAGE", c(0x7dd3fc), ALIGN_CENTER);
    }
    return;
#endif

    // ---- Phase 1 (0..1500ms): Chroma-Lock E.D.I.T.H. + scanline + underline ----
    if (nowMs < 1500) {
        float e = easeOut((float)nowMs / 600.0f);
        int off = (int)lroundf((1.0f - e) * 14.0f);
        if (cv.hit(40, 56, 240, 90)) {
            if (off > 0) {
                cv.text(font_logo, 160 - off, 108, "E.D.I.T.H.", c(0xff2e63), ALIGN_CENTER);
                cv.text(font_logo, 160 + off, 108, "E.D.I.T.H.", c(0x00f0ff), ALIGN_CENTER);
            }
            cv.text(font_logo, 160, 108, "E.D.I.T.H.", c(th.txt), ALIGN_CENTER);
        }
        if (nowMs > 150 && nowMs < 1050) {
            int sx = 72 + (int)((nowMs - 150) * 176 / 900);
            cv.fillRect(sx, 68, 2, 46, c(th.acc));
        }
        float ul = easeOut((float)((int)nowMs - 780) / 360.0f);
        if (ul > 0.01f) {
            int uw = (int)(176 * ul);
            cv.fillRect(160 - uw / 2, 118, uw, 2, c(th.acc));
        }
        if (nowMs > 900 && cv.hit(20, 124, 280, 22)) {
            cv.text(font_small, 160, 138, "CHROMA-LOCK  ENGAGING DASH", c(th.lab), ALIGN_CENTER);
        }
        drawBox(cv, 70, 160, 180, 6, th.frame, th.frameLine, 1);
        float pb = clampf((float)nowMs / 1350.0f, 0.0f, 1.0f);
        cv.fillRect(72, 162, (int)(176 * pb), 2, c(th.acc));
        // Smooth fade-out on the last 200ms into Phase 2 Staggered Bloom
        if (nowMs >= 1300 && cv.px) {
            float fadeA = 1.0f - clampf((float)(nowMs - 1300) / 200.0f, 0.0f, 1.0f);
            const uint16_t bbg0 = c(th.bg);
            const int bgR0 = (bbg0 >> 11) & 31, bgG0 = (bbg0 >> 5) & 63, bgB0 = bbg0 & 31;
            const int a256 = (int)(fadeA * 256.0f), inv = 256 - a256;
            const int n = cv.w * cv.h;
            for (int i = 0; i < n; i++) {
                uint16_t d = cv.px[i];
                if (d == bbg0) continue;
                int r = (((d >> 11) & 31) * a256 + bgR0 * inv) >> 8;
                int g = (((d >> 5) & 63) * a256 + bgG0 * inv) >> 8;
                int b = ((d & 31) * a256 + bgB0 * inv) >> 8;
                cv.px[i] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
        return;
    }
    nowMs -= 1500;

    // ---- Ring / Classic "Staggered Bloom" helpers (boot) ----
    auto mkBv = [&](float sweep) -> MkView {
        MkView bv = v;
        bv.stale = false;
        int targetRpm = v.stale ? 0 : v.rpm;
        bv.rpm = (int)(targetRpm + (rpmScale_ - targetRpm) * sweep);
        bv.speed = v.stale ? (int)(sweep * 199.0f) : v.speed;
        bv.gear = v.stale ? (int)(sweep * 6.0f) : v.gear;
        for (int p = 0; p < MKP_COUNT; p++) {
            float baseV = (!v.stale && v.has[p]) ? v.val[p] : kMeta[p].minV;
            bv.has[p] = true;
            bv.val[p] = baseV + (kMeta[p].maxV - baseV) * sweep;
        }
        bv.val[MKP_RPM] = (float)bv.rpm;
        bv.val[MKP_SPEED] = (float)bv.speed;
        bv.val[MKP_GEAR] = (float)bv.gear;
        return bv;
    };
    const uint16_t bbg = c(th.bg);
    const int bgR_ = (bbg >> 11) & 31, bgG_ = (bbg >> 5) & 63, bgB_ = bbg & 31;
    auto fadeTo = [&](int x0, int y0, int w, int h, float a) {
        if (a >= 0.995f || !cv.px) return;
        const int ya = (y0 > cv.y0) ? y0 : cv.y0;
        const int yb = (y0 + h < cv.y0 + cv.h) ? (y0 + h) : (cv.y0 + cv.h);
        const int xa = (x0 > 0) ? x0 : 0;
        const int xb = (x0 + w < cv.w) ? (x0 + w) : cv.w;
        const int a256 = (int)(clampf(a, 0.0f, 1.0f) * 256.0f), inv = 256 - a256;
        for (int sy = ya; sy < yb; sy++) {
            uint16_t *row = cv.px + (sy - cv.y0) * cv.w;
            for (int x = xa; x < xb; x++) {
                uint16_t d = row[x];
                if (d == bbg) continue;
                int r = (((d >> 11) & 31) * a256 + bgR_ * inv) >> 8;
                int g = (((d >> 5) & 63) * a256 + bgG_ * inv) >> 8;
                int b = ((d & 31) * a256 + bgB_ * inv) >> 8;
                row[x] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
    };
    auto fatan2 = [](float y, float x) -> float {
        float ax = fabsf(x), ay = fabsf(y);
        float mx = (ax > ay) ? ax : ay, mn = (ax > ay) ? ay : ax;
        if (mx < 1e-6f) return 0.0f;
        float a = mn / mx, s = a * a;
        float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
        if (ay > ax) r = 1.5707964f - r;
        if (x < 0.0f) r = 3.1415927f - r;
        if (y < 0.0f) r = -r;
        return r;
    };

    if (nowMs < 1850) {
        if (driveUi_ == 0) {
            // RING Mode: Staggered Bloom - the real dash is drawn at its start state, then the arc grows around the
            // ring, the wings glide in row by row and the footer fades up. Never a blank frame, never a jump.
            MkView bv0 = mkBv(0.0f);
            drawDriveRing(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            if (cv.px) {
                const float aC = easeOut((float)nowMs / 500.0f);
                const float a0 = 2.3247785f, aSpan = 4.7752208f;
                for (int ly = 0; ly < cv.h; ly++) {
                    int sy = cv.y0 + ly;
                    if (sy >= 218) continue;
                    uint16_t *row = cv.px + ly * cv.w;
                    int dy = sy - 109;
                    int xEndL = (cv.w < 194) ? cv.w : 194;
                    for (int x = 0; x < xEndL; x++) {
                        uint16_t d = row[x];
                        if (d == bbg) continue;
                        int dx = x - 104;
                        int r2 = dx * dx + dy * dy;
                        float al;
                        if (r2 < 58 * 58) {
                            al = aC;
                        } else {
                            float rel = fatan2((float)dy, (float)dx) - a0;
                            while (rel < 0.0f) rel += 6.2831853f;
                            float q = rel / aSpan;
                            if (q > 1.0f) q = 1.0f;
                            al = easeOut(((float)nowMs - 250.0f - q * 700.0f) / 280.0f);
                        }
                        if (al >= 0.995f) continue;
                        int a256 = (int)(al * 256.0f), inv = 256 - a256;
                        int r = (((d >> 11) & 31) * a256 + bgR_ * inv) >> 8;
                        int g = (((d >> 5) & 63) * a256 + bgG_ * inv) >> 8;
                        int b = ((d & 31) * a256 + bgB_ * inv) >> 8;
                        row[x] = (uint16_t)((r << 11) | (g << 5) | b);
                    }
                    int rowIdx = (sy < 68) ? 0 : (sy < 114 ? 1 : (sy < 160 ? 2 : 3));
                    float w = easeOut(((float)nowMs - (350.0f + rowIdx * 170.0f)) / 380.0f);
                    if (w < 0.995f) {
                        int sl = (int)lroundf(126.0f * (1.0f - w));
                        for (int x = cv.w - 1; x >= 194; x--) row[x] = (x - sl >= 194) ? row[x - sl] : bbg;
                    }
                }
                for (int i = 0; i < 4; i++) {
                    float w = easeOut(((float)nowMs - (350.0f + i * 170.0f)) / 380.0f);
                    int ya = (i == 0) ? 0 : (i == 1 ? 68 : (i == 2 ? 114 : 160));
                    int yb = (i == 0) ? 68 : (i == 1 ? 114 : (i == 2 ? 160 : 218));
                    fadeTo(194, ya, 126, yb - ya, w);
                }
            }
            return;
        }

        if (driveUi_ == 3) {
            // OUTRUN NIGHT Boot: Horizon Ignition Sweep (sky fades in -> highway unrolls -> 4 slots bloom)
            MkView bv0 = mkBv(0.0f);
            drawDriveApex(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            fadeTo(0, 0, 320, 86, easeOut((float)nowMs / 360.0f));
            if (nowMs < 300) {
                cv.fillRect(0, 86, 320, 86, 0x0000);
            } else {
                float hu = easeOut(((float)nowMs - 300.0f) / 700.0f);
                int revY = 86 + (int)lroundf(86.0f * hu);
                if (revY < 172) {
                    cv.fillRect(0, revY, 320, 172 - revY, 0x0000);
                    cv.fillRect(0, revY - 1, 320, 2, c(0x00F0FF));
                    if (revY > 87) cv.fillRect(0, revY - 2, 320, 1, c(0xFF2E88));
                }
            }
            static const int ox[4] = { 4, 83, 162, 241 };
            for (int i = 0; i < 4; i++) {
                fadeTo(ox[i], 178, 75, 40, easeOut(((float)nowMs - (850.0f + i * 110.0f)) / 320.0f));
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 1050.0f) / 420.0f));
            return;
        }

        if (driveUi_ == 2) {
            // JDM80S Mode: Key-ON VFD Bulb Check (0..1000ms) -> Sequential Cascade (1000..2050ms)
            cv.fillRect(0, 0, 320, 240, c(0x05080A));
            uint16_t scanCol = c(0x090E12);
            for (int y = 0; y < 240; y += 4) cv.fillRect(0, y, 320, 2, scanCol);

            int barsLit = 24, coolBars = 5, spdNum = 888;
            bool showDigits = true;
            const char *gearStr = "8";
            const char *msg = "VFD BULB CHECK";
            if (nowMs < 900) {
                bool blink = (nowMs >= 80 && nowMs < 180);
                if (blink) { barsLit = 0; coolBars = 0; showDigits = false; gearStr = ""; }
            } else {
                float u = easeOut((float)(nowMs - 900) / 950.0f);
                barsLit = (int)lroundf((1.0f - u) * 24.0f);
                coolBars = clampi((int)lroundf((1.0f - u) * 5.0f), 1, 5);
                spdNum = (int)lroundf((1.0f - u) * 188.0f);
                gearStr = "N";
                msg = "E.D.I.T.H. // VFD OK";
            }

            for (int i = 0; i < 24; i++) {
                int bx = 8 + i * 6;
                int rise = (i < 9) ? (int)lroundf((9 - i) * 2.0f) : 0;
                int by = 6 + rise;
                int bh = 15 - (rise / 3);
                uint16_t col = c(0x112224);
                if (i < barsLit) col = (i >= 20) ? c(0xFF334B) : (i >= 16 ? c(0xFF9F1C) : c(0x2EE6A6));
                cv.fillRect(bx * 2, by * 2, 8, bh * 2, col);
            }

            jdm7SegNum(cv, spdNum, 94, 43, 18, 33, 3, 4, c(0x2EE6A6), c(0x0D1C1C), showDigits);
            jdmPxText(cv, "KM/H", 94, 80, 1, c(0x6EE7B7), ALIGN_RIGHT);

            cv.fillRect(204, 84, 54, 86, c(0x0B141A));
            cv.fillRect(204, 84, 54, 2, c(0x1B3B3A));
            cv.fillRect(204, 168, 54, 2, c(0x1B3B3A));
            if (gearStr[0]) jdmPxText(cv, gearStr, 115, 49, 4, c(0xFFBE0B), ALIGN_CENTER);
            jdmPxText(cv, "GEAR", 115, 76, 1, c(0x587275), ALIGN_CENTER);

            cv.fillRect(266, 84, 42, 86, c(0x0B141A));
            cv.fillRect(266, 84, 42, 2, c(0x1B3B3A));
            cv.fillRect(266, 168, 42, 2, c(0x1B3B3A));
            jdmPxText(cv, "COOL", 143, 45, 1, c(0x6EE7B7), ALIGN_CENTER);
            for (int i = 0; i < 5; i++) {
                uint16_t sc = c(0x122124);
                if (i < coolBars) sc = (i >= 4) ? c(0xFF334B) : (i >= 3 ? c(0xFFBE0B) : c(0x2EE6A6));
                cv.fillRect(274, (69 - i * 4) * 2, 26, 6, sc);
            }

            cv.fillRect(16, 184, 288, 34, c(0x0C151A));
            cv.fillRect(16, 184, 288, 2, c(0x193336));
            jdmPxText(cv, msg, 80, 98, 1, c(0x2EE6A6), ALIGN_CENTER);
            return;
        }

        if (driveUi_ == 4) {
            // R34 MFD Mode: Row-by-Row Telemetry Cascade (top header + 7 horizontal bars + footer)
            MkView bv0 = mkBv(0.0f);
            drawDriveR34(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            fadeTo(0, 0, 320, 28, easeOut((float)nowMs / 360.0f));
            for (int r = 0; r < 7; r++) {
                int ry = 28 + r * 27;
                int rh = (r == 6) ? (218 - ry) : 27;
                fadeTo(0, ry, 320, rh, easeOut(((float)nowMs - (180.0f + r * 130.0f)) / 340.0f));
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 1100.0f) / 400.0f));
            return;
        }

        if (driveUi_ == 5) {
            // MECHA PIXEL HUD Boot: Emerald/Cyan visor CRT beam opens from center + 4 bottom bays cascade
            MkView bv0 = mkBv(0.0f);
            drawDrivePixel(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            const int cy = 90;
            if (nowMs < 180) {
                cv.fillRect(0, 0, 320, 168, 0x0000);
                int hw = (int)lroundf(152.0f * easeOut((float)nowMs / 160.0f));
                if (hw > 0) cv.fillRect(160 - hw, cy - 1, hw * 2, 2, c(0x2EE6A6));
            } else {
                int hh = (int)lroundf(90.0f * easeOut((float)(nowMs - 180) / 760.0f));
                if (hh < 90) {
                    int yTop = cy - hh;
                    int yBot = cy + hh;
                    if (yTop > 0) cv.fillRect(0, 0, 320, yTop, 0x0000);
                    if (yBot < 168) cv.fillRect(0, yBot, 320, 168 - yBot, 0x0000);
                    if (hh < 88) {
                        if (yTop >= 0 && yTop < 168) cv.fillRect(0, yTop, 320, 2, c(0x2EE6A6));
                        if (yBot - 2 >= 0 && yBot <= 168) cv.fillRect(0, yBot - 2, 320, 2, c(0x00F0FF));
                    }
                }
            }
            static const int mx[4] = { 10, 86, 162, 238 };
            for (int i = 0; i < 4; i++) {
                fadeTo(mx[i], 170, 72, 42, easeOut(((float)nowMs - (800.0f + i * 110.0f)) / 320.0f));
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 1020.0f) / 420.0f));
            return;
        }

        if (driveUi_ == 6) {
            // MFD ARC Mode: 6-Pod Staggered Bloom (3x2 grid)
            MkView bv0 = mkBv(0.0f);
            drawDriveMfdArc(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            fadeTo(0, 0, 320, 32, easeOut((float)nowMs / 380.0f));
            static const int colX[3] = { 0, 107, 214 };
            static const int colW[3] = { 107, 107, 106 };
            static const int rowY[2] = { 32, 125 };
            for (int i = 0; i < 6; i++) {
                fadeTo(colX[i % 3], rowY[i / 3], colW[i % 3], 93,
                       easeOut(((float)nowMs - (200.0f + i * 140.0f)) / 380.0f));
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 1050.0f) / 450.0f));
            return;
        }

        if (driveUi_ == 7 || driveUi_ == 8) {
            // GT-7 AMBER / ICE Mode: Ignition Dim-Up smoothly from pure black regardless of active theme bg
            MkView bv0 = mkBv(0.0f);
            drawDriveGt7(cv, bv0, nowMs, driveUi_ == 8);
            drawFooter(cv, bv0, nowMs);
            float al = easeOut((float)nowMs / 1150.0f);
            if (al < 0.995f && cv.px) {
                const int a256 = (int)(clampf(al, 0.0f, 1.0f) * 256.0f);
                const int ya = (cv.y0 > 0) ? cv.y0 : 0;
                const int yb = (cv.y0 + cv.h < 218) ? (cv.y0 + cv.h) : 218;
                for (int sy = ya; sy < yb; sy++) {
                    uint16_t *row = cv.px + (sy - cv.y0) * cv.w;
                    for (int x = 0; x < cv.w; x++) {
                        uint16_t d = row[x];
                        if (d == 0) continue;
                        int r = (((d >> 11) & 31) * a256) >> 8;
                        int g = (((d >> 5) & 63) * a256) >> 8;
                        int b = ((d & 31) * a256) >> 8;
                        row[x] = (uint16_t)((r << 11) | (g << 5) | b);
                    }
                }
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 700.0f) / 480.0f));
            return;
        }

        if (driveUi_ == 9) {
            // CLASSIC V2 Mode: Staggered Bloom directly into the 6-card full-screen dash (no v1 flash/snap)
            MkView bv0 = mkBv(0.0f);
            drawDriveClassicV2(cv, bv0, nowMs);
            drawFooter(cv, bv0, nowMs);
            fadeTo(0, 0, 320, 33, easeOut((float)nowMs / 420.0f));
            static const int colX[3] = { 3, 109, 215 };
            static const int rowY[2] = { 33, 126 };
            for (int i = 0; i < 6; i++) {
                fadeTo(colX[i % 3], rowY[i / 3], 102, 89,
                       easeOut(((float)nowMs - (220.0f + i * 140.0f)) / 380.0f));
            }
            fadeTo(0, 218, 320, 22, easeOut(((float)nowMs - 1050.0f) / 450.0f));
            return;
        }

        // CLASSIC Mode: Staggered Bloom - real dash at its start state, boxes bloom in one by one
        {
            MkView bv0 = mkBv(0.0f);
            drawRpmBar(cv, bv0);
            if (cv.hit(0, 24, 320, 26)) {
                cv.text(font_small, 4, 46, "RPM", c(th.lab));
                char rb[12]; snprintf(rb, sizeof rb, "%d", (bv0.rpm / 10) * 10);
                drawValText(cv, font_rpm, 34, 46, rb, th, th.txt, ALIGN_LEFT, true);
                drawGearInd(cv, bv0, nowMs);
                cv.text(font_small, 316, 46, "SWEEP", c(th.warn), ALIGN_RIGHT);
            }
            drawCard(cv, bv0, 2, 50, 104, 132, 0, true);
            drawCard(cv, bv0, 110, 50, 103, 64, 1, false);
            drawCard(cv, bv0, 216, 50, 102, 64, 2, false);
            drawCard(cv, bv0, 110, 118, 103, 64, 3, false);
            drawCard(cv, bv0, 216, 118, 102, 64, 4, false);
            if (cv.hit(2, 188, 316, 26)) {
                drawBox(cv, 2, 188, 316, 26, th.panel, th.line, th.lw);
                cv.text(font_small, 160, 205, "E.D.I.T.H.  OBD-II  READY", c(th.acc), ALIGN_CENTER);
            }
            fadeTo(0, 0, 320, 50, easeOut((float)nowMs / 450.0f));
            const int bx[5] = { 2, 110, 216, 110, 216 }, by[5] = { 50, 50, 50, 118, 118 };
            const int bw[5] = { 104, 103, 102, 103, 102 }, bh[5] = { 132, 64, 64, 64, 64 };
            for (int i = 0; i < 5; i++)
                fadeTo(bx[i], by[i], bw[i], bh[i], easeOut(((float)nowMs - (250.0f + i * 150.0f)) / 360.0f));
            fadeTo(0, 186, 320, 30, easeOut(((float)nowMs - 1000.0f) / 450.0f));
        }
    } else {
        // Phase 2 (1850..4450ms): Weighty, smooth 2.6s Opening Ceremony sweep
        float u = clampf((float)(nowMs - 1850) / 2600.0f, 0.0f, 1.0f);
        float sweep = (u < 0.42f) ? easeInOut(u / 0.42f)
                    : (u < 0.54f) ? 1.0f
                    : (1.0f - easeInOut((u - 0.54f) / 0.46f));
        MkView bv = v;
        bv.stale = false;
        int targetRpm = v.stale ? 0 : v.rpm;
        int maxCeremonyRpm = rpmScale_;
        bv.rpm = (int)(targetRpm + (maxCeremonyRpm - targetRpm) * sweep);
        bv.speed = v.stale ? (int)(sweep * 199.0f) : v.speed;
        bv.gear = v.stale ? (int)(sweep * 6.0f) : v.gear;
        for (int p = 0; p < MKP_COUNT; p++) {
            float baseV = (!v.stale && v.has[p]) ? v.val[p] : kMeta[p].minV;
            bv.has[p] = true;
            bv.val[p] = baseV + (kMeta[p].maxV - baseV) * sweep;
        }
        bv.val[MKP_RPM] = (float)bv.rpm;
        bv.val[MKP_SPEED] = (float)bv.speed;
        bv.val[MKP_GEAR] = (float)bv.gear;
        if (u >= 0.99f) bv = v;   // land exactly on the live view: no jump when boot ends

        if (driveUi_ == 0) {
            drawDriveRing(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 2) {
            drawDriveJdm80s(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 3) {
            drawDriveApex(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 4) {
            drawDriveR34(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 5) {
            drawDrivePixel(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 6) {
            drawDriveMfdArc(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 7 || driveUi_ == 8) {
            drawDriveGt7(cv, bv, nowMs, driveUi_ == 8);
            drawFooter(cv, bv, nowMs);
            return;
        }
        if (driveUi_ == 9) {
            drawDriveClassicV2(cv, bv, nowMs);
            drawFooter(cv, bv, nowMs);
            return;
        }

        // CLASSIC Mode sweep
        drawRpmBar(cv, bv);
        if (cv.hit(0, 24, 320, 26)) {
            cv.text(font_small, 4, 46, "RPM", c(th.lab));
            char rb[12]; snprintf(rb, sizeof rb, "%d", (bv.rpm / 10) * 10);
            drawValText(cv, font_rpm, 34, 46, rb, th, th.txt, ALIGN_LEFT, true);
            drawGearInd(cv, bv, nowMs);
            cv.text(font_small, 316, 46, u > 0.85f ? "READY" : "SWEEP", c(u > 0.85f ? th.segMid : th.warn), ALIGN_RIGHT);
        }
        drawCard(cv, bv, 2, 50, 104, 132, 0, true);
        drawCard(cv, bv, 110, 50, 103, 64, 1, false);
        drawCard(cv, bv, 216, 50, 102, 64, 2, false);
        drawCard(cv, bv, 110, 118, 103, 64, 3, false);
        drawCard(cv, bv, 216, 118, 102, 64, 4, false);
        if (cv.hit(2, 188, 316, 26)) {
            drawBox(cv, 2, 188, 316, 26, th.panel, th.line, th.lw);
            cv.text(font_small, 160, 205, "E.D.I.T.H.  OBD-II  READY", c(th.acc), ALIGN_CENTER);
        }
    }
}

void MockupUI::drawFooter(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const int W = uiW();
    const int fy = is480() ? 290 : 218;
    const int fh = is480() ? 30 : 22;
    if (!cv.hit(0, fy, W, fh)) return;
    const MkTheme &th = T();
    cv.fillRect(0, fy, W, fh, c(th.bg));
    cv.fillRect(0, fy, W, 1, c(th.track));

    uint8_t domPage = (swiping() && fabsf(swipeX_) > (W * 0.5f)) ? swipeOtherPage_ : page_;
#if defined(EDITH_MOTO_BUILD)
    static const char *const kNames[MK_PAGE_COUNT] = { "DASH", "DATA", "DRAG", "DIAG", "SETUP", "AFR MAP" };
#else
    static const char *const kNames[MK_PAGE_COUNT] = { "DASH", "DATA", "GRAPH", "DRAG", "DIAG", "SETUP", "MOCHI" };
#endif
    const char *lbl = kNames[domPage % MK_PAGE_COUNT];
    if (sub_ == MK_SUB_FOCUS) lbl = "FOCUS";
    else if (sub_ == MK_SUB_GEARCAL) lbl = "GEAR CAL";
    else if (sub_ == MK_SUB_THEMECUST) lbl = "CUSTOM";
    else if (sub_ == MK_SUB_SERVICE) lbl = "SERVICE";
    else if (sub_ == MK_SUB_TRIP) lbl = "TRIP AI";
    else if (sub_ == MK_SUB_HV) lbl = "HV BATT";
    else if (sub_ == MK_SUB_DPF) lbl = "DPF";
    else if (sub_ == MK_SUB_WARMUP) lbl = "WARM-UP";
    else if (sub_ == MK_SUB_PORTAL) lbl = "WIFI PORTAL";
    else if (sub_ == MK_SUB_SHIFTPICK) lbl = "SHIFT FX";

    const int ty = is480() ? 311 : 234;
    const float dy = is480() ? 305.0f : 230.0f;
    const int dotX0 = is480() ? 172 : 118;
    const int dotStep = is480() ? 18 : 13;

    cv.text(font_bold, is480() ? 16 : 12, ty, "<", c(th.lab));
    cv.text(font_bold, is480() ? 32 : 24, ty, lbl, c(th.txt));
    cv.text(font_bold, is480() ? 116 : 82, ty, ">", c(th.lab));

    for (int i = 0; i < MK_PAGE_COUNT; i++) {
        int cx = dotX0 + i * dotStep;
        cv.fillCircle((float)cx, dy, is480() ? 3.0f : 2.2f, c(th.dot));
    }
    float activeDotX = (float)(dotX0 + domPage * dotStep);
    if (swiping() && sub_ == MK_SUB_NONE) {
        int diff = (int)swipeOtherPage_ - (int)page_;
        if (abs(diff) == 1) {
            float frac = clampf(fabsf(swipeX_) / (float)W, 0.0f, 1.0f);
            activeDotX = (dotX0 + page_ * dotStep) * (1.0f - frac) + (dotX0 + swipeOtherPage_ * dotStep) * frac;
        }
    }
    cv.fillCircle(activeDotX, dy, is480() ? 4.8f : 3.6f, c(th.acc));

    bool live = !v.stale;
    cv.fillCircle(is480() ? 372.0f : 244.0f, dy, is480() ? 4.0f : 3.0f, c(simMode_ ? th.warn : (live ? th.acc : th.dot)));
    const char *st = simMode_ ? (autoSim_ ? "AUTO SIM" : "SIM ON") : (live ? "OBD LIVE" : (v.linkMsg[0] ? v.linkMsg : "OBD IDLE"));
    cv.text(font_small, is480() ? 470 : 314, ty, st, c(simMode_ ? th.warn : (live ? th.acc : th.lab)), ALIGN_RIGHT);
}

void MockupUI::drawRpmBar(Canvas &cv, const MkView &v) {
    const int W = uiW();
    const int H = is480() ? 32 : 24;
    if (!cv.hit(0, 0, W, H)) return;
    const MkTheme &th = T();
    drawBox(cv, is480() ? 2 : 1, 0, W - (is480() ? 4 : 2), H, th.frame, th.frameLine, 1);
    const int inX = is480() ? 6 : 4;
    const int inY = is480() ? 5 : 4;
    const int inW = W - inX * 2;
    const int inH = is480() ? 21 : 15;
    cv.fillRect(inX, inY, inW, inH, c(th.barIn));

    if (!v.stale) {
        int R = v.rpm;
        const int maxRpm = rpmScale_;
        const int warnSpan = (maxRpm <= 5000) ? 750 : 1000;
        const int midSpan  = (maxRpm <= 5000) ? 1250 : 1500;
        auto zoneCol = [&](int r) -> uint32_t {
            if (r > shiftRpm_) return 0xff2e2e;
            if (r > shiftRpm_ - warnSpan) return 0xffa800;
            if (r > shiftRpm_ - midSpan) return 0xffe600;
            return 0x00e676;
        };
        bool flash = (R >= shiftRpm_);
        bool blink = ((millis() / 100) % 2) == 0;

        if (flash) {
            if (shiftStyle_ == MK_SHIFT_DOT) {
                const float x0 = is480() ? 24.0f : 16.0f;
                const float step = is480() ? 28.8f : 19.2f;
                const float cy = is480() ? 15.5f : 11.5f;
                const float rad = is480() ? 7.0f : 5.0f;
                for (int i = 0; i < 16; i++) {
                    float cx = x0 + i * step;
                    uint32_t col = blink ? ((i >= 5 && i <= 10) ? 0xffffff : th.bad) : th.shiftFill;
                    cv.fillCircle(cx, cy, rad, c(col));
                }
            } else if (shiftStyle_ == MK_SHIFT_CTR) {
                uint32_t col = blink ? th.bad : th.shiftFill;
                const int segStep = is480() ? 22 : 15;
                const int segW = is480() ? 19 : 13;
                const int segH = is480() ? 17 : 12;
                const int segY = is480() ? 7 : 6;
                const int leftX0 = is480() ? 15 : 10;
                const int rightX0 = W - leftX0 - segW;
                for (int i = 0; i < 10; i++) {
                    cv.fillRect(leftX0 + i * segStep, segY, segW, segH, c(col));
                    cv.fillRect(rightX0 - i * segStep, segY, segW, segH, c(col));
                }
                if (blink) cv.fillRect(W / 2 - (is480() ? 24 : 18), segY - 1, is480() ? 48 : 36, segH + 2, c(0xffffff));
            } else if (shiftStyle_ == MK_SHIFT_CHASE) {
                const float x0 = is480() ? 9.0f : 6.0f;
                const float step = is480() ? 29.25f : 19.5f;
                const int cellW = is480() ? 25 : 17;
                const int cellH = is480() ? 19 : 13;
                const int cellY = is480() ? 7 : 5;
                int pos = (int)(millis() / 90) % 16;
                for (int i = 0; i < 16; i++) {
                    int dist = (i - pos + 16) % 16;
                    uint32_t col = dist == 0 ? 0xffffff : (dist == 1 ? th.bad : th.shiftFill);
                    cv.fillRect((int)(x0 + i * step), cellY, cellW, cellH, c(col));
                }
            } else if (shiftStyle_ == MK_SHIFT_COUNT) {
                cv.fillRect(inX, inY + 1, inW, inH - 2, c(blink ? th.bad : th.shiftFill));
                cv.textOutline(font_bold, W / 2, is480() ? 22 : 16, "SHIFT!", c(blink ? 0xffffff : th.bad), c(0x000000), ALIGN_CENTER);
            } else {
                cv.fillRect(inX, inY + 1, inW, inH - 2, c(blink ? th.bad : th.shiftFill));
            }
        } else {
            if (shiftStyle_ == MK_SHIFT_DOT) {
                int lit = clampi((int)lroundf((float)R / maxRpm * 16.0f), 0, 16);
                const float x0 = is480() ? 24.0f : 16.0f;
                const float step = is480() ? 28.8f : 19.2f;
                const float cy = is480() ? 15.5f : 11.5f;
                const float rad = is480() ? 7.0f : 5.0f;
                for (int i = 0; i < 16; i++) {
                    int r = (i + 1) * maxRpm / 16;
                    cv.fillCircle(x0 + i * step, cy, rad, c(i < lit ? zoneCol(r) : th.track));
                }
            } else if (shiftStyle_ == MK_SHIFT_CTR) {
                int lit = clampi((int)lroundf((float)R / maxRpm * 10.0f), 0, 10);
                const int segStep = is480() ? 22 : 15;
                const int segW = is480() ? 19 : 13;
                const int segH = is480() ? 17 : 12;
                const int segY = is480() ? 7 : 6;
                const int leftX0 = is480() ? 15 : 10;
                const int rightX0 = W - leftX0 - segW;
                for (int i = 0; i < 10; i++) {
                    int r = (i + 1) * maxRpm / 10;
                    uint16_t col = c(i < lit ? zoneCol(r) : th.track);
                    cv.fillRect(leftX0 + i * segStep, segY, segW, segH, col);
                    cv.fillRect(rightX0 - i * segStep, segY, segW, segH, col);
                }
            } else if (shiftStyle_ == MK_SHIFT_SWEEP) {
                const int swW = inW - 4;
                int pw = clampi((int)((float)swW * R / maxRpm), 0, swW);
                for (int px = 0; px < pw; px += 4) {
                    int r = px * maxRpm / swW;
                    cv.fillRect(inX + 2 + px, inY + 2, 4, inH - 4, c(zoneCol(r)));
                }
            } else if (shiftStyle_ == MK_SHIFT_CHASE) {
                int lit = clampi((int)lroundf((float)R / maxRpm * 16.0f), 0, 16);
                const float x0 = is480() ? 9.0f : 6.0f;
                const float step = is480() ? 29.25f : 19.5f;
                const int cellW = is480() ? 25 : 17;
                const int cellH = is480() ? 19 : 13;
                const int cellY = is480() ? 7 : 5;
                for (int i = 0; i < 16; i++) {
                    int r = (i + 1) * maxRpm / 16;
                    cv.fillRect((int)(x0 + i * step), cellY, cellW, cellH, c(i < lit ? zoneCol(r) : th.track));
                }
            } else if (shiftStyle_ == MK_SHIFT_COUNT) {
                const int swW = inW - 4;
                int pw = clampi((int)((float)swW * R / maxRpm), 0, swW);
                for (int px = 0; px < pw; px += 4) {
                    int r = px * maxRpm / swW;
                    cv.fillRect(inX + 2 + px, inY + 2, 4, inH - 4, c(zoneCol(r)));
                }
                int rem = shiftRpm_ - R; if (rem < 0) rem = 0;
                uint32_t rc = rem > 1500 ? 0x00e676 : rem > 700 ? 0xffe600 : rem > 300 ? 0xffa800 : 0xff2e2e;
                char rs[8]; snprintf(rs, sizeof rs, "%d", (rem + 5) / 10 * 10);
                cv.textOutline(font_bold, W / 2, is480() ? 22 : 16, rs, c(rc), c(0x000000), ALIGN_CENTER);
            } else {
                int lit = clampi((int)lroundf((float)R / maxRpm * 20.0f), 0, 20);
                const int segStep = is480() ? 22 : 15;
                const int segW = is480() ? 19 : 13;
                const int segH = is480() ? 17 : 12;
                const int segY = is480() ? 7 : 6;
                const int x0 = is480() ? 19 : 11;
                for (int i = 0; i < lit; i++) {
                    int r = (i + 1) * maxRpm / 20;
                    cv.fillRect(x0 + i * segStep, segY, segW, segH, c(zoneCol(r)));
                }
            }
        }
        int span = W - 20;
        int pkx = 10 + (int)((float)span * clampf(peakRpm_ / maxRpm, 0.0f, 1.0f));
        cv.fillRect(pkx - 1, 0, is480() ? 3 : 2, is480() ? 3 : 2, c(th.txt));
    }
    int span = W - 20;
    int shx = 10 + (int)((float)span * clampf((float)shiftRpm_ / (float)rpmScale_, 0.0f, 1.0f));
    cv.fillRect(shx - 1, H - 4, is480() ? 3 : 2, is480() ? 3 : 2, c(th.bad));
}

void MockupUI::drawGearInd(Canvas &cv, const MkView &v, uint32_t nowMs, int yOverride) {
    const int gx = is480() ? 190 : 120;
    const int gy = (yOverride >= 0) ? yOverride : (is480() ? 33 : 24);
    const int gw = is480() ? 180 : 140;
    const int gh = is480() ? 33 : 26;
    if (gearUi_ == MK_GEAR_OFF || !cv.hit(gx, gy, gw, gh)) return;
    const MkTheme &th = T();
    char gStr[4] = "-";
    if (!v.stale) {
        if (v.gear == -2) strcpy(gStr, "R");
        else if (v.gear == 0) strcpy(gStr, "N");
        else if (v.gear >= 1 && v.gear <= 7) snprintf(gStr, sizeof gStr, "%d", v.gear);
    }
    bool blink = ((nowMs / 120) % 2) == 0;
    bool hot = !v.stale && v.rpm >= shiftRpm_;

    const int cx = is480() ? 278 : 186;
    if (gearUi_ == MK_GEAR_BOX) {
        int w = is480() ? 46 : 34, h = is480() ? 31 : 25;
        int x = cx - w / 2, y = gy;
        bool isRev = (strcmp(gStr, "R") == 0);
        uint32_t bc = (hot && blink) ? th.bad : (isRev ? th.warn : th.panel);
        uint32_t fc = hot ? th.bad : (isRev ? th.warn : th.acc);
        drawBox(cv, x, y, w, h, bc, fc, 1);
        cv.fillRect(x + 3, y + 3, w - 6, 2, c(fc));
        const GaugeFont &gf = (isRev || strcmp(gStr, "7") == 0 || strcmp(gStr, "-") == 0) ? font_bold : font_gear;
        cv.text(gf, cx, y + (is480() ? 24 : 20), gStr, c((hot && blink) ? 0xffffff : (isRev ? th.onAcc : th.txt)), ALIGN_CENTER);
    } else {
        int n = gears_ + 2; // R, N, 1..gears_
        int cw = is480() ? 15 : 11, gap = is480() ? 2 : 1, tw = n * (cw + gap) - gap, x0 = cx - tw / 2;
        int bh = is480() ? 31 : 25;
        for (int i = 0; i < n; i++) {
            char lb[4];
            if (i == 0) strcpy(lb, "R");
            else if (i == 1) strcpy(lb, "N");
            else snprintf(lb, sizeof lb, "%d", i - 1);
            bool on = (strcmp(lb, gStr) == 0);
            bool isRev = (i == 0);
            int x = x0 + i * (cw + gap);
            if (on) {
                cv.fillRect(x, gy, cw, bh, c((hot && blink) ? th.bad : (isRev ? th.warn : th.acc)));
                const GaugeFont &gf = (isRev || i == 8) ? font_bold : font_gear;
                cv.text(gf, x + cw / 2, gy + (is480() ? 22 : 18), lb, c((hot && blink) ? 0xffffff : th.onAcc), ALIGN_CENTER);
            } else {
                drawBox(cv, x, gy + (is480() ? 7 : 6), cw, is480() ? 18 : 14, th.bg, th.track, 1, false, true);
                cv.text(font_small, x + cw / 2, gy + (is480() ? 20 : 16), lb, c(th.lab), ALIGN_CENTER);
            }
        }
    }
}

void MockupUI::drawCard(Canvas &cv, const MkView &v, int x, int y, int w, int h, int idx, bool big) {
    if (!cv.hit(x, y, w, h)) return;
    const MkTheme &th = T();
    int p = cards_[idx];
    float val = paramValue(v, p);
    uint32_t col = paramColor(v, p, val);
    bool sf = big && !v.stale && v.rpm >= shiftRpm_;
    const bool isFuelTank = (p == MKP_FUEL_LVL && !sf);
    bool isBad  = !v.stale && (col == th.bad);
    bool isWarn = !v.stale && (col == th.warn);
    const int ci = (idx >= 0 && idx < 6) ? idx : 0;
    uint32_t bgCol = (th.cardBgs[ci] != 0) ? th.cardBgs[ci] : th.panel;
    bool tiled = (th.cardBgs[ci] != 0);
    uint32_t bCol = (th.cardLines[ci] != 0) ? th.cardLines[ci] : (tiled ? bgCol : th.line);
    const bool tallCard = !big && ((!is480() && h >= 82) || (is480() && h >= 110));
    int lw = th.lw;
    if (isFuelTank) {
        uint32_t tankBg = (tiled || isLightTheme(th)) ? 0x0d1117 : th.panel;
        uint32_t liqCol = 0x0d7a5f;
        uint32_t surfCol = 0x34f5c5;
        if (!v.stale && v.has[MKP_FUEL_LVL]) {
            if (val <= 10.0f) {
                liqCol = 0x9e1424;
                surfCol = 0xff4d6a;
                bCol = ((millis() / 120) % 2 == 0) ? 0xffffff : 0xff6b81;
                lw = 2;
            } else if (val < 25.0f) {
                liqCol = 0x9c5a00;
                surfCol = 0xffd000;
                bCol = 0xffe600;
                lw = 2;
            } else if (tiled) {
                bCol = 0x1ea884;
            }
        } else if (tiled) {
            bCol = 0x1ea884;
        }
        uint32_t labCol = 0xebeff5;
        uint32_t valCol = 0xffffff;
        drawBox(cv, x, y, w, h, tankBg, bCol, lw, true, false);
        if (!v.stale && v.has[MKP_FUEL_LVL]) {
            float pct = clampf(val / 100.0f, 0.0f, 1.0f);
            int inX = x + lw, inY = y + lw, inW = w - lw * 2, inH = h - lw * 2;
            int fillH = (int)lroundf((float)inH * pct);
            if (inW > 0 && fillH > 0) {
                int fy = inY + inH - fillH;
                cv.fillRect(inX, fy, inW, fillH, c(liqCol));
                if (fillH >= 2 && fillH < inH) {
                    cv.fillRect(inX, fy, inW, 2, c(surfCol));
                }
            }
        }
        drawBox(cv, x, y, w, h, 0, bCol, lw, false, true);
        cv.text(font_label, x + (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramName(p), c(labCol));

        char vs[16] = "--";
        if (!v.stale && v.has[MKP_FUEL_LVL]) {
            fmtVal(vs, sizeof vs, val, kMeta[p].dec);
        }

        if (big) {
            cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
            const bool noDig = (strcmp(vs, "--") == 0 || strcmp(vs, "-") == 0);
            const GaugeFont &fn = (noDig || strlen(vs) > 3) ? font_num28 : font_dash_speed;
            drawValText(cv, fn, x + w / 2, y + (is480() ? 104 : 76), vs, th, valCol, ALIGN_CENTER, true, true);
        } else if (tallCard) {
            cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
            if (v.stale) {
                cv.fillRect(x + w / 2 - 14, y + h / 2 + 2, 11, 4, c(0xdbe4f0));
                cv.fillRect(x + w / 2 + 3,  y + h / 2 + 2, 11, 4, c(0xdbe4f0));
            } else {
                const bool useBig = (strlen(vs) <= 3);
                const GaugeFont &fn = is480() ? (useBig ? font_dash_speed : font_num40) : (useBig ? font_num40 : font_num28);
                drawValText(cv, fn, x + w / 2, y + h / 2 + (is480() ? 16 : 12), vs, th, valCol, ALIGN_CENTER, true, true);
            }
        } else {
            cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
            if (v.stale) {
                cv.fillRect(x + w - 34, y + (is480() ? 52 : 40), 10, 4, c(0xdbe4f0));
                cv.fillRect(x + w - 21, y + (is480() ? 52 : 40), 10, 4, c(0xdbe4f0));
            } else {
                drawValText(cv, is480() ? font_num40 : font_num28, x + w - 9, y + (is480() ? 66 : 49), vs, th, valCol, ALIGN_RIGHT, true, true);
            }
        }
        cv.fillTriangle((float)(x + w - 2), (float)(y + h - 2),
                        (float)(x + w - 7), (float)(y + h - 2),
                        (float)(x + w - 2), (float)(y + h - 7), c(tiled ? 0xffffff : bCol));
        return;
    }
    if (tiled && !sf) {
        if (isBad) {
            bgCol = 0xc80028;
            bCol = ((millis() / 120) % 2 == 0) ? 0xffffff : 0xff6b81;
            lw = 2;
        } else if (isWarn) {
            bgCol = 0xb85d00;
            bCol = 0xffe600;
            lw = 2;
        }
    } else if (!tiled && isBad) {
        bCol = th.bad;
    }
    uint32_t labCol = sf ? th.shiftTxt : (tiled ? 0xebeff5 : th.lab);
    uint32_t valCol = sf ? 0xffffff : (tiled ? 0xffffff : (p == MKP_SPEED ? th.txt : col));

    drawBox(cv, x, y, w, h, sf ? th.shiftFill : bgCol, bCol, lw);
    cv.text(font_label, x + (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramName(p), c(labCol));

    char vs[16] = "--";
    if (!v.stale && (v.has[p] || p == MKP_SPEED || p == MKP_RPM)) {
        if (p == MKP_GEAR) {
            if (v.gear == -2) strcpy(vs, "R");
            else if (v.gear == 0) strcpy(vs, "N");
            else if (v.gear >= 1 && v.gear <= 7) snprintf(vs, sizeof vs, "%d", v.gear);
            else strcpy(vs, "-");
        } else {
            fmtVal(vs, sizeof vs, val, paramDec(p));
        }
    }

    if (big) {
        cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
        const bool noDig = (strcmp(vs, "--") == 0 || strcmp(vs, "-") == 0);
        const bool isChr = (strcmp(vs, "N") == 0 || strcmp(vs, "R") == 0);
        const GaugeFont &fn = isChr ? font_bold : ((noDig || strlen(vs) > 3) ? font_num28 : font_dash_speed);
        drawValText(cv, fn, x + w / 2, y + (is480() ? 104 : 76), vs, th, valCol, ALIGN_CENTER, true);
        if (p == MKP_SPEED) {
            char mx[16]; snprintf(mx, sizeof mx, "MAX:%d", (int)lroundf(mph_ ? maxSpeed_ * 0.621371f : maxSpeed_));
            cv.text(font_small, x + (is480() ? 8 : 5), y + h - 8, mx, c(labCol));
        }
    } else if (tallCard) {
        cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
        if (v.stale) {
            cv.fillRect(x + w / 2 - 14, y + h / 2 + 2, 11, 4, c(tiled ? 0xdbe4f0 : th.dimV));
            cv.fillRect(x + w / 2 + 3,  y + h / 2 + 2, 11, 4, c(tiled ? 0xdbe4f0 : th.dimV));
        } else if (strcmp(vs, "N") == 0 || strcmp(vs, "R") == 0) {
            drawValText(cv, font_bold, x + w / 2, y + h / 2 + (is480() ? 14 : 10), vs, th, valCol, ALIGN_CENTER, false);
        } else {
            const bool useBig = (strlen(vs) <= 3);
            const GaugeFont &fn = is480() ? (useBig ? font_dash_speed : font_num40) : (useBig ? font_num40 : font_num28);
            drawValText(cv, fn, x + w / 2, y + h / 2 + (is480() ? 16 : 12), vs, th, valCol, ALIGN_CENTER, true);
        }
        if (kMeta[p].bar) {
            float rawBarV = ((fahr_ && isTempParam(p)) || (boostPsi_ && p == MKP_BOOST)) ? v.val[p] : val;
            float n = v.stale ? 0.0f : clampf((rawBarV - kMeta[p].minV) / (kMeta[p].maxV - kMeta[p].minV), 0.0f, 1.0f);
            uint32_t barCol = tiled ? (isWarn ? 0xffe600 : 0xffffff) : ((isBad || isWarn) ? col : th.acc);
            int by = y + h - (is480() ? 12 : 9);
            int bh = is480() ? 6 : 5;
            int bx = x + (is480() ? 8 : 5);
            int bw = w - (is480() ? 16 : 10);
            cv.fillRect(bx, by, bw, bh, c(tiled ? 0x181c24 : th.track));
            cv.fillRect(bx, by, (int)(bw * n), bh, c(barCol));
        }
    } else {
        cv.text(font_small, x + w - (is480() ? 8 : 5), y + (is480() ? 18 : 15), paramUnit(p), c(labCol), ALIGN_RIGHT);
        if (v.stale) {
            cv.fillRect(x + w - 34, y + (is480() ? 52 : 40), 10, 4, c(tiled ? 0xdbe4f0 : th.dimV));
            cv.fillRect(x + w - 21, y + (is480() ? 52 : 40), 10, 4, c(tiled ? 0xdbe4f0 : th.dimV));
        } else if (strcmp(vs, "N") == 0 || strcmp(vs, "R") == 0) {
            drawValText(cv, font_bold, x + w - 10, y + (is480() ? 58 : 46), vs, th, valCol, ALIGN_RIGHT, false);
        } else {
            drawValText(cv, is480() ? font_num40 : font_num28, x + w - 9, y + (is480() ? 66 : 49), vs, th, valCol, ALIGN_RIGHT, true);
        }
        if (kMeta[p].bar) {
            float rawBarV = ((fahr_ && isTempParam(p)) || (boostPsi_ && p == MKP_BOOST)) ? v.val[p] : val;
            float n = v.stale ? 0.0f : clampf((rawBarV - kMeta[p].minV) / (kMeta[p].maxV - kMeta[p].minV), 0.0f, 1.0f);
            uint32_t barCol = tiled ? (isWarn ? 0xffe600 : 0xffffff) : ((isBad || isWarn) ? col : th.acc);
            int by = y + h - (is480() ? 10 : 7);
            int bh = is480() ? 4 : 3;
            int bx = x + (is480() ? 6 : 4);
            int bw = w - (is480() ? 14 : 10);
            cv.fillRect(bx, by, bw, bh, c(tiled ? 0x181c24 : th.track));
            cv.fillRect(bx, by, (int)(bw * n), bh, c(barCol));
        }
    }
    cv.fillTriangle((float)(x + w - 2), (float)(y + h - 2),
                    (float)(x + w - 7), (float)(y + h - 2),
                    (float)(x + w - 2), (float)(y + h - 7), c(tiled ? 0xffffff : bCol));
}

static void drawHexOutline(Canvas &cv, int cx, int cy, int r, uint16_t col) {
    int bx0 = cx - r - 2, by0 = cy - r - 2;
    int bw  = 2 * r + 5,  bh  = 2 * r + 5;
    if (!cv.hit(bx0, by0, bw, bh)) return;
    int yLo = by0 > cv.y0 ? by0 : cv.y0;
    int yHi = (by0 + bh - 1 < cv.y0 + cv.h - 1) ? (by0 + bh - 1) : (cv.y0 + cv.h - 1);
    int xLo = bx0 > (cv.x0 + cv.clipX0) ? bx0 : (cv.x0 + cv.clipX0);
    int xHi = (bx0 + bw - 1 < cv.x0 + cv.clipX1 - 1) ? (bx0 + bw - 1) : (cv.x0 + cv.clipX1 - 1);
    const float apothem = (float)r * 0.8660254f; // r * cos(30 deg)
    for (int py = yLo; py <= yHi; py++) {
        float dy = fabsf((float)py - (float)cy);
        for (int px = xLo; px <= xHi; px++) {
            float dx = fabsf((float)px - (float)cx);
            // Exact SDF for pointy-top regular hexagon
            float d = fmaxf(dx, dx * 0.5f + dy * 0.8660254f) - apothem;
            float cov = 1.0f - fabsf(d) * 1.15f;
            if (cov > 0.02f) {
                uint8_t a = (uint8_t)clampi((int)(cov * 255.0f), 0, 255);
                cv.blendPixel(px, py, col, a);
            }
        }
    }
}

static void drawHexOutlineClipped(Canvas &cv, float hx, float hy, float r,
                                  int dialCx, int dialCy, float maxR, uint16_t col) {
    int bx = (int)floorf(hx - r) - 1;
    int by = (int)floorf(hy - r) - 1;
    int bs = (int)ceilf(2.0f * r) + 3;
    if (!cv.hit(bx, by, bs, bs)) return;
    const float maxR2 = maxR * maxR;
    for (int i = 0; i < 6; i++) {
        float a0 = 0.5236f + (float)i * 1.0472f;
        float a1 = 0.5236f + (float)((i + 1) % 6) * 1.0472f;
        float x0 = hx + cosf(a0) * r, y0 = hy + sinf(a0) * r;
        float x1 = hx + cosf(a1) * r, y1 = hy + sinf(a1) * r;
        for (int s = 0; s <= 12; s++) {
            float t = (float)s / 12.0f;
            float px = x0 + (x1 - x0) * t;
            float py = y0 + (y1 - y0) * t;
            float dx = px - (float)dialCx, dy = py - (float)dialCy;
            if (dx * dx + dy * dy <= maxR2) {
                cv.pixel((int)lroundf(px), (int)lroundf(py), col);
            }
        }
    }
}

static void draw7SegH(Canvas &cv, int bx, int by, int bw, int t, uint16_t col, uint16_t glowCol) {
    int k = t / 2;
    if (glowCol) {
        cv.blendRect(bx + k - 1, by - 1, bw - 2 * k + 2, t + 2, glowCol, 90);
    }
    cv.fillRect(bx + k, by, bw - 2 * k, t, col);
    for (int i = 0; i < k; i++) {
        cv.fillRect(bx + i, by + k - i, 1, 2 * i + 1, col);
        cv.fillRect(bx + bw - 1 - i, by + k - i, 1, 2 * i + 1, col);
    }
}

static void draw7SegV(Canvas &cv, int bx, int by, int bh, int t, uint16_t col, uint16_t glowCol) {
    int k = t / 2;
    if (glowCol) {
        cv.blendRect(bx - 1, by + k - 1, t + 2, bh - 2 * k + 2, glowCol, 90);
    }
    cv.fillRect(bx, by + k, t, bh - 2 * k, col);
    for (int i = 0; i < k; i++) {
        cv.fillRect(bx + k - i, by + i, 2 * i + 1, 1, col);
        cv.fillRect(bx + k - i, by + bh - 1 - i, 2 * i + 1, 1, col);
    }
}

static void draw7SegStr(Canvas &cv, const char *s, int x, int y, int h, uint16_t col, TextAlign align, bool glow = false) {
    static const uint8_t kSeg[11] = {
        0x7E, 0x30, 0x6D, 0x79, 0x33, 0x5B, 0x5F, 0x70, 0x7F, 0x7B, 0x01 // 0..9, '-'
    };
    int w = (int)(h * 0.54f);
    int t = (h >= 24) ? 4 : 3;
    int gap = (h >= 24) ? 4 : 3;
    int dotW = t + 1;

    int totalW = 0;
    for (const char *p = s; *p; p++) totalW += (*p == '.') ? (dotW + 2) : (w + gap);
    if (totalW > gap) totalW -= gap;

    int cx = (align == ALIGN_CENTER) ? (x - totalW / 2) : (align == ALIGN_RIGHT) ? (x - totalW) : x;
    int top = y - h;
    if (!cv.hit(cx - 2, top - 2, totalW + 4, h + 4)) return;

    uint16_t glowCol = glow ? col : 0;
    int hh = (h - t) / 2;
    for (const char *p = s; *p; p++) {
        char ch = *p;
        if (ch == '.') {
            if (glowCol) cv.blendRect(cx - 1, y - t - 1, t + 2, t + 2, glowCol, 90);
            cv.fillRect(cx, y - t, t, t, col);
            cx += dotW + 2;
            continue;
        }
        uint8_t m = 0;
        if (ch >= '0' && ch <= '9') m = kSeg[ch - '0'];
        else if (ch == '-') m = kSeg[10];
        else if (ch == 'N') m = 0x76;
        else if (ch == 'n') m = 0x15;
        if (m & 64) draw7SegH(cv, cx + 1, top, w - 2, t, col, glowCol);
        if (m & 32) draw7SegV(cv, cx + w - t, top + 1, hh, t, col, glowCol);
        if (m & 16) draw7SegV(cv, cx + w - t, top + hh + t - 1, hh, t, col, glowCol);
        if (m & 8)  draw7SegH(cv, cx + 1, y - t, w - 2, t, col, glowCol);
        if (m & 4)  draw7SegV(cv, cx, top + hh + t - 1, hh, t, col, glowCol);
        if (m & 2)  draw7SegV(cv, cx, top + 1, hh, t, col, glowCol);
        if (m & 1)  draw7SegH(cv, cx + 1, top + hh, w - 2, t, col, glowCol);
        cx += w + gap;
    }
}

static void drawEdithCrest(Canvas &cv, int cx, int cy, uint16_t borderCol, uint16_t fillCol) {
    if (!cv.hit(cx - 28, cy - 8, 56, 16)) return;
    // Sleek slanted parallelogram crest banner around EDITH
    cv.hspan((float)(cx - 23), (float)(cx + 26), cy - 7, borderCol);
    cv.hspan((float)(cx - 26), (float)(cx + 23), cy + 6, borderCol);
    cv.line((float)(cx - 23), (float)(cy - 7), (float)(cx - 26), (float)(cy + 6), borderCol);
    cv.line((float)(cx + 26), (float)(cy - 7), (float)(cx + 23), (float)(cy + 6), borderCol);
    // Crisp morphological outlined EDITH wordmark inside crest
    cv.textOutline(font_bold, cx, cy + 4, "EDITH", fillCol, borderCol, ALIGN_CENTER, 1, 255, false);
}

// Compact 2-span-per-row LUT for CAG Dual-Ring gauge on heap (~17.8 KB)
struct RingSpan {
    uint8_t  x0;
    uint8_t  len;
    uint16_t off;
};
static RingSpan s_ringSpans[200][2];
static uint8_t *s_ringLut = nullptr;
static bool     s_ringLutReady = false;
static int      s_ringLutMaxK = 0;

static void initRingLut(int maxK) {
#if defined(EDITH_MOTO_BUILD)
    maxK = clampi(maxK, 10, 14);
#else
    maxK = clampi(maxK, 5, 8);
#endif
    if (s_ringLutReady && s_ringLutMaxK == maxK) return;

    // Exact CAG / Defi ZD concentric radii inside 200x200 dial box (radius 100 from dial center)
    const float rScaleArc = 58.5f; // inner scale ring with 12 inward ticks (0..60)
    const float rInBarIn  = 59.5f; // inner radius of inner bar
    const float rMid      = 70.5f; // middle separator ring
    const float rOut      = 92.5f; // outer radius of thick RPM bar (22 px thick!)
    const float rNotch    = 88.5f; // stepped outer notch radius at each major number
    const float rBezel    = 96.5f; // stepped outer bezel outer radius
    const float a0 = 2.3247785f, aSpan = 4.7752208f, notchHalf = 0.068f;
    const float tickStep = aSpan / (float)maxK;
    const float inTickStep = aSpan / 12.0f;
    const float minR2 = (rScaleArc - 6.0f) * (rScaleArc - 6.0f);
    const float maxR2 = (rBezel + 2.5f) * (rBezel + 2.5f);

    if (!s_ringLut) {
        memset(s_ringSpans, 0, sizeof s_ringSpans);
        uint32_t total = 0;
        for (int py = 0; py < 200; py++) {
            float cy0 = (float)(py - 100);
            float cy2 = cy0 * cy0;
            int spanIdx = 0;
            bool inSpan = false;
            uint8_t startX = 0;
            for (int px = 0; px < 200; px++) {
                float cx0 = (float)(px - 100);
                float rc2 = cx0 * cx0 + cy2;
                bool need = (rc2 >= minR2 && rc2 <= maxR2) && !(cy0 > 6.0f && fabsf(cx0) < cy0 - 6.0f);
                if (need && !inSpan) {
                    if (spanIdx < 2) {
                        inSpan = true;
                        startX = (uint8_t)px;
                    } else {
                        inSpan = true;
                        startX = s_ringSpans[py][1].x0;
                        total -= s_ringSpans[py][1].len;
                        spanIdx = 1;
                    }
                } else if (!need && inSpan) {
                    uint8_t len = (uint8_t)(px - startX);
                    s_ringSpans[py][spanIdx] = { startX, len, (uint16_t)total };
                    total += len;
                    spanIdx++;
                    inSpan = false;
                }
            }
            if (inSpan) {
                uint8_t len = (uint8_t)(200 - startX);
                s_ringSpans[py][spanIdx] = { startX, len, (uint16_t)total };
                total += len;
            }
        }

        s_ringLut = (uint8_t *)malloc(total);
        if (!s_ringLut) return;
    }
    s_ringLutReady = true;
    s_ringLutMaxK = maxK;

    for (int py = 0; py < 200; py++) {
        float cy0 = (float)(py - 100);
        for (int s = 0; s < 2; s++) {
            const RingSpan &sp = s_ringSpans[py][s];
            if (sp.len == 0) continue;
            for (int k = 0; k < sp.len; k++) {
                int px = sp.x0 + k;
                float cx0 = (float)(px - 100);

                // 4x4 subpixel supersampling per pixel (runs once -> silky smooth stepped bezel & ticks)
                int hitRingCol = 0, hitAccCol = 0, hitRpm = 0, hitInner = 0;
                float uSum = 0.0f;
                int uCnt = 0;
                for (int sy = 0; sy < 4; sy++) {
                    float dy = cy0 + ((float)sy - 1.5f) * 0.25f;
                    for (int sx = 0; sx < 4; sx++) {
                        float dx = cx0 + ((float)sx - 1.5f) * 0.25f;
                        float r = sqrtf(dx * dx + dy * dy);
                        if (r < rScaleArc - 5.5f || r > rBezel + 1.0f) continue;

                        float ang = atan2f(dy, dx);
                        float rel = ang - a0;
                        if (rel < 0.0f) rel += 6.283185f;
                        if (rel > aSpan) continue;
                        float u = rel / aSpan;

                        int nearTick = (int)lroundf(u * (float)maxK);
                        float dtick = fabsf(rel - (float)nearTick * tickStep);
                        bool inNotch = (dtick < notchHalf);
                        float outerLimit = inNotch ? rNotch : rBezel;
                        float wallDist = r * fabsf(dtick - notchHalf);
                        float endCapDist = r * fminf(rel, aSpan - rel);

                        // Inner 0..60 scale ticks pointing inward from rScaleArc
                        int nearInTick = (int)lroundf(u * 12.0f);
                        float dInTick = r * fabsf(rel - (float)nearInTick * inTickStep);
                        bool isMajorIn = ((nearInTick & 1) == 0);
                        float tickInLen = isMajorIn ? 4.6f : 2.6f;
                        bool onInTick = (r >= rScaleArc - tickInLen && r <= rScaleArc && dInTick <= (isMajorIn ? 0.85f : 0.65f));

                        bool onBezel = (r >= outerLimit - 2.3f && r <= outerLimit);
                        bool onWall  = (wallDist <= 1.15f && r >= rNotch - 2.3f && r <= rBezel);
                        bool onCap   = (endCapDist <= 1.25f && r >= rScaleArc - 0.9f && r <= outerLimit);
                        bool onMid   = (fabsf(r - rMid) <= 0.95f);
                        bool onScale = (fabsf(r - rScaleArc) <= 0.90f);

                        if (onBezel || onWall || onCap || onMid) {
                            hitRingCol++;
                        } else if (r > rMid + 0.95f && r < outerLimit - 2.3f) {
                            hitRpm++;
                            uSum += u;
                            uCnt++;
                        } else if (r > rScaleArc + 0.90f && r < rMid - 0.95f) {
                            hitInner++;
                            uSum += u;
                            uCnt++;
                        } else if (onScale || onInTick) {
                            hitAccCol++;
                        }
                    }
                }

                uint8_t code = 0;
                if (hitRingCol >= 10) {
                    code = 248;
                } else if (hitAccCol >= 10 && hitInner == 0 && hitRpm == 0) {
                    code = 255;
                } else if (hitRpm > 0 && hitRpm >= hitInner && uCnt > 0) {
                    float uAvg = uSum / (float)uCnt;
                    int idx60 = clampi((int)(uAvg * 59.0f), 0, 59);
                    int seam = (hitRingCol >= 7) ? 2 : ((hitRingCol >= 2) ? 1 : 0);
                    code = (uint8_t)(1 + seam * 60 + idx60);
                } else if (hitInner > 0 && uCnt > 0) {
                    float uAvg = uSum / (float)uCnt;
                    int idx30 = clampi((int)(uAvg * 29.0f), 0, 29);
                    int seam = ((hitRingCol + hitAccCol) >= 3) ? 1 : 0;
                    code = (uint8_t)(181 + seam * 30 + idx30);
                } else if (hitRingCol > 0) {
                    int step = clampi((hitRingCol * 6) / 10, 0, 5);
                    code = (uint8_t)(242 + step);
                } else if (hitAccCol > 0) {
                    int step = clampi((hitAccCol * 5) / 10, 0, 4);
                    code = (uint8_t)(250 + step);
                }
                s_ringLut[sp.off + k] = code;
            }
        }
    }
}

void MockupUI::drawDriveRing(Canvas &cv, const MkView &v, uint32_t nowMs) {
#if defined(EDITH_MOTO_BUILD)
    const int maxK = clampi(rpmScale_ / 1000, 10, 14);
#else
    const int maxK = clampi(rpmScale_ / 1000, 5, 8);
#endif
    if ((!s_ringLutReady || s_ringLutMaxK != maxK) && (btReady_ || nowMs > 6000)) initRingLut(maxK);
    const MkTheme &th = T();
    const bool isLight = isLightTheme(th);
    const int W = uiW();
    const int cx = is480() ? 152 : 104, cy = is480() ? 145 : 109;
    const int rScaleArc = is480() ? 77 : 58, rMid = is480() ? 93 : 70, rOut = is480() ? 123 : 92, rBezel = is480() ? 128 : 96;
    const float a0 = 2.3247785f, aSpan = 4.7752208f;
    const float maxRpmScale = (float)(maxK * 1000);
    const bool shift = !v.stale && v.rpm >= shiftRpm_;

    // CAG signature ice-cyan bezel & inner arc colors (theme-adaptive)
    const uint16_t bezelCol = isLight ? c(th.line) : blend565(135, 0xFFFF, c(th.acc));
    const uint16_t ringCol  = shift ? c(th.bad) : bezelCol;
    const uint16_t accCol   = c(th.acc);
    const uint16_t trackCol = isLight ? c(0xcbd5e1) : blend565(95, c(th.track), 0x0000);
    const uint16_t wingLineCol = isLight ? c(th.line) : bezelCol;
    const uint16_t panCol   = isLight ? c(th.panel) : blend565(140, c(th.panel), 0x0000);

    // Outer RPM bar u (0..6000 RPM matching the 0..6 x1000/RPM scale)
    float rpmU = v.stale ? 0.0f : clampf((float)v.rpm / maxRpmScale, 0.0f, 1.0f);

    // Inner bar (0..60 scale) follows Speed (0..180 km/h, 3 km/h per scale tick) or center parameter if changed
    int pInner = cards_[0];
    float innerU = 0.0f;
    if (!v.stale) {
        if (pInner == MKP_SPEED || pInner == MKP_GEAR) {
            float spdVal = mph_ ? v.speed * 0.621371f : (float)v.speed;
            innerU = clampf(spdVal / (mph_ ? 120.0f : 180.0f), 0.0f, 1.0f);
        } else if (v.has[pInner] || pInner == MKP_RPM) {
            float iv = (fahr_ && isTempParam(pInner)) ? v.val[pInner] : paramValue(v, pInner);
            float minV = kMeta[pInner].minV, maxV = kMeta[pInner].maxV;
            innerU = (maxV > minV) ? clampf((iv - minV) / (maxV - minV), 0.0f, 1.0f) : 0.0f;
        }
    }

    // Precompute right-wing row backgrounds, stripes, and alert colors
    uint16_t rowFill[4] = { panCol, panCol, panCol, panCol };
    uint16_t rowStripe[4] = {};
    bool     rowTiled[4] = {};
    uint32_t rowParamCol[4] = { shift ? th.bad : th.txt, th.txt, th.txt, th.txt };
    for (int r = 0; r < 4; r++) {
        uint8_t alert = 0;
        if (r == 0) {
            if (!v.stale) {
                if (shift) { alert = 2; rowParamCol[0] = th.bad; }
                else if (v.rpm >= shiftRpm_ - 1000) { alert = 1; rowParamCol[0] = th.warn; }
            }
        } else {
            int p = cards_[r];
            float val = paramValue(v, p);
            uint32_t pcol = paramColor(v, p, val);
            rowParamCol[r] = (pcol == th.acc) ? th.txt : pcol;
            if (!v.stale) {
                if (pcol == th.bad) alert = 2;
                else if (pcol == th.warn) alert = 1;
            }
        }
        if (th.cardBgs[r] != 0) {
            rowTiled[r] = true;
            rowFill[r] = (alert == 2) ? c(0xc80028) : ((alert == 1) ? c(0xb85d00) : c(th.cardBgs[r]));
        } else {
            rowTiled[r] = false;
            rowFill[r] = panCol;
            rowStripe[r] = th.cardLines[r] ? c(th.cardLines[r]) : 0;
        }
    }

    // 1) Draw Right Curved Telemetry Wing FIRST (with double stepped outer border matching CAG photo)
    const int wy = is480() ? 16 : 16, wh = is480() ? 256 : 188, rowH = wh / 4; // 480: y=16..272 (64px/row)
    const float wingEdge = is480() ? 470.0f : 313.0f;
    const float wingCurveDen = is480() ? 520.0f : 300.0f;
    if (cv.hit(is480() ? 248 : 168, wy - 3, W - (is480() ? 248 : 168), wh + 6)) {
        int y0w = (cv.y0 > wy) ? cv.y0 : wy;
        int y1w = (cv.y0 + cv.h - 1 < wy + wh) ? (cv.y0 + cv.h - 1) : (wy + wh);
        for (int y = y0w; y <= y1w; y++) {
            int dy = y - cy;
            int rxSq = rBezel * rBezel - dy * dy;
            int xLeft = (rxSq > 0) ? (cx + (int)sqrtf((float)rxSq) - 1) : (cx + (is480() ? 50 : 38));
            float xRf = wingEdge - (float)(dy * dy) / wingCurveDen;
            int xRight = (int)floorf(xRf);
            if (xRight <= xLeft) continue;

            int row = clampi((y - wy) / rowH, 0, 3);
            bool isTopBot = (y <= wy + 1 || y >= wy + wh - 1);
            bool isDiv = false;
            for (int r = 1; r < 4; r++) {
                int ry = wy + r * rowH;
                if (y == ry || y == ry + 1) { isDiv = true; break; }
            }
            if (isTopBot || isDiv) {
                cv.fillRect(xLeft, y, xRight - xLeft + 1, 1, wingLineCol);
                uint8_t aaR = (uint8_t)clampi((int)((xRf - (float)xRight) * 255.0f), 0, 255);
                if (aaR > 0 && xRight + 1 < W) cv.blendPixel(xRight + 1, y, wingLineCol, aaR);
            } else {
                cv.fillRect(xLeft, y, xRight - xLeft + 1, 1, rowFill[row]);
                if (rowStripe[row] != 0 && xRight - xLeft > 10) {
                    cv.fillRect(xLeft + 2, y, 2, 1, rowStripe[row]);
                }
                // Sub-pixel anti-aliased double stepped outer wing border
                cv.hspan(xRf - 5.2f, xRf - 3.5f, y, wingLineCol);
                cv.hspan(xRf - 1.7f, xRf + 0.3f, y, wingLineCol);
            }
        }
    }

    // 2) Precompute fixed CAG gradient for the RPM bar (Ice Blue -> Mint Green -> Lemon Yellow -> Red, independent of theme)
    uint16_t rpmGrad[60];
    uint16_t c0 = c(0x48b8ff);
    uint16_t c1 = c(0xa8f5c8);
    uint16_t c2 = c(0xfff048);
    uint16_t c3 = c(0xff3838);
    for (int i = 0; i < 60; i++) {
        float u = (float)i / 59.0f;
        if (u <= 0.32f) {
            uint8_t a = (uint8_t)clampi((int)(u / 0.32f * 255.0f), 0, 255);
            rpmGrad[i] = blend565(a, c1, c0);
        } else if (u <= 0.54f) {
            uint8_t a = (uint8_t)clampi((int)((u - 0.32f) / 0.22f * 255.0f), 0, 255);
            rpmGrad[i] = blend565(a, c2, c1);
        } else if (u <= 0.80f) {
            rpmGrad[i] = c2;
        } else {
            uint8_t a = (uint8_t)clampi((int)((u - 0.80f) / 0.20f * 255.0f), 0, 255);
            rpmGrad[i] = blend565(a, c3, c2);
        }
    }

    float rpmPos = rpmU * 59.0f;
    int rpmCut = (rpmU > 0.0f) ? (int)rpmPos : -1;
    uint8_t rpmTipAlpha = (rpmU > 0.0f) ? (uint8_t)clampi((int)((rpmPos - (float)(int)rpmPos) * 255.0f), 0, 255) : 0;
    float peakU = v.stale ? 0.0f : clampf(peakRpm_ / maxRpmScale, 0.0f, 1.0f);
    int peakIdx = (peakU > 0.02f) ? clampi((int)lroundf(peakU * 59.0f), 0, 59) : -1;
    const uint16_t peakCol = (peakRpm_ >= (float)shiftRpm_) ? c(0xff3838) : (isLight ? c(0x0f172a) : 0xFFFF);
    float inPos = innerU * 29.0f;
    int inCut = (innerU > 0.008f) ? (int)inPos : -1;
    uint8_t inTipAlpha = (innerU > 0.008f) ? (uint8_t)clampi((int)((inPos - (float)(int)inPos) * 255.0f), 0, 255) : 0;
    static const uint8_t kAlpha[7] = { 55, 42, 85, 130, 175, 215, 245 };

    const int lutHalf = is480() ? 133 : 100;
    int yMin = (cv.y0 > cy - lutHalf) ? cv.y0 : (cy - lutHalf);
    int yMax = (cv.y0 + cv.h - 1 < cy + lutHalf - 1) ? (cv.y0 + cv.h - 1) : (cy + lutHalf - 1);
    int xMin = (cv.x0 + cv.clipX0 > cx - lutHalf) ? (cv.x0 + cv.clipX0) : (cx - lutHalf);
    int xMax = (cv.x0 + cv.clipX1 - 1 < cx + lutHalf - 1) ? (cv.x0 + cv.clipX1 - 1) : (cx + lutHalf - 1);
    if (xMin < 0) xMin = 0;
    if (xMax > W - 2) xMax = W - 2;

    // 3) Render Dual-Ring from precomputed 4x4 supersampled LUT with inner-seam AA
    if (s_ringLutReady && s_ringLut && xMin <= xMax) {
        const int gx0 = cx - 100;
        const uint16_t darkTipCol = isLight ? c(0x1e293b) : c(0x120e00);
        for (int y = yMin; y <= yMax; y++) {
            int py = is480() ? (((y - cy) * 3) / 4 + 100) : (y - cy + 100);
            if (py < 0 || py >= 200) continue;
            for (int s = 0; s < 2; s++) {
                const RingSpan &sp = s_ringSpans[py][s];
                if (sp.len == 0) continue;
                int sx0 = is480() ? (cx + ((int)sp.x0 - 100) * 4 / 3) : (gx0 + sp.x0);
                int sx1 = is480() ? (cx + (((int)sp.x0 + (int)sp.len - 100) * 4 + 2) / 3) : (sx0 + sp.len - 1);
                if (sx0 < xMin) sx0 = xMin;
                if (sx1 > xMax) sx1 = xMax;
                if (sx0 > sx1) continue;
                for (int x = sx0; x <= sx1; x++) {
                    int lx = is480() ? clampi(((x - cx) * 3) / 4 + 100, (int)sp.x0, (int)sp.x0 + (int)sp.len - 1) : (x - gx0);
                    uint8_t code = s_ringLut[sp.off + (lx - sp.x0)];
                    if (code == 0) continue;
                    if (code <= 180) {
                        int seam = (code - 1) / 60;
                        int idx  = (code - 1) % 60;
                        uint16_t pxCol = trackCol;
                        if (idx <= rpmCut) pxCol = rpmGrad[idx];
                        else if (idx == rpmCut + 1 && rpmCut >= 0 && rpmCut < 58) {
                            pxCol = (rpmTipAlpha > 140) ? blend565(rpmTipAlpha, rpmGrad[idx], darkTipCol) : darkTipCol;
                        } else if (peakIdx > rpmCut + 1 && idx == peakIdx) {
                            pxCol = peakCol;
                        }
                        if (seam == 1) pxCol = blend565(82, ringCol, pxCol);
                        else if (seam == 2) pxCol = blend565(170, ringCol, pxCol);
                        cv.pixel(x, y, pxCol);
                    } else if (code <= 240) {
                        int seam = (code - 181) / 30;
                        int idx  = (code - 181) % 30;
                        uint16_t pxCol = trackCol;
                        if (idx <= inCut) pxCol = accCol;
                        else if (idx == inCut + 1 && inTipAlpha > 8) pxCol = blend565(inTipAlpha, accCol, trackCol);
                        if (seam == 1) pxCol = blend565(120, ringCol, pxCol);
                        cv.pixel(x, y, pxCol);
                    } else if (code == 248) {
                        cv.pixel(x, y, ringCol);
                    } else if (code >= 241 && code <= 247) {
                        if (code == 241 && !th.glow) continue;
                        cv.blendPixel(x, y, ringCol, kAlpha[code - 241]);
                    } else if (code == 255) {
                        cv.pixel(x, y, accCol);
                    } else {
                        if (code == 249 && !th.glow) continue;
                        cv.blendPixel(x, y, accCol, kAlpha[code - 249]);
                    }
                }
            }
        }
    }

    // 4) Outer RPM numbers overlaid on the thick RPM bar (step by 2 at >=12K so moto digits stay crisp)
    const int numStep = (maxK >= 12) ? 2 : 1;
    for (int i = 0; i <= maxK; i += numStep) {
        float ta = a0 + aSpan * (float)i / (float)maxK;
        float rn = (float)(rMid + rOut) * 0.5f - 1.5f;
        int lx = cx + (int)lroundf(cosf(ta) * rn);
        int ly = cy + (int)lroundf(sinf(ta) * rn) + 6;
        if (cv.hit(lx - 10, ly - 15, 20, 18)) {
            char nb[4]; snprintf(nb, sizeof nb, "%d", i);
            uint16_t outCol = isLight ? c(0xffffff) : 0x0000;
            uint16_t fgCol  = isLight ? c(0x060c14) : 0xFFFF;
            cv.textOutline(font_num18, lx, ly, nb, fgCol, outCol, ALIGN_CENTER, 2, 255, false);
        }
    }

    // 5) Inner scale numbers (0, 10, 20, 30, 40, 50, 60) inside rScaleArc
    for (int m = 0; m <= 6; m++) {
        float ta = a0 + aSpan * (float)m / 6.0f;
        float rl = (float)rScaleArc - 11.5f;
        int lx = cx + (int)lroundf(cosf(ta) * rl);
        int ly = cy + (int)lroundf(sinf(ta) * rl) + 4;
        if (cv.hit(lx - 10, ly - 10, 20, 12)) {
            char sb[4]; snprintf(sb, sizeof sb, "%d", m * 10);
            cv.text(font_small, lx, ly, sb, c(th.txt), ALIGN_CENTER);
        }
    }

    // 6) Center 7-Hexagon Flower Cluster + EDITH Crest + Glowing Hero Readout (cards_[0])
    {
        uint16_t hexCol = blend565(isLight ? 95 : 120, bezelCol, c(th.bg));
        const int hexCy = cy + 1;
        const int hexR  = is480() ? 15 : 11;
        const float ringDist = is480() ? 25.4f : 19.05f;
        drawHexOutline(cv, cx, hexCy, hexR, hexCol);
        for (int k = 0; k < 6; k++) {
            float ang = (float)k * 1.0471976f;
            int hx = cx + (int)lroundf(cosf(ang) * ringDist);
            int hy = hexCy + (int)lroundf(sinf(ang) * ringDist);
            drawHexOutline(cv, hx, hy, hexR, hexCol);
        }
    }

    // Stylized EDITH crest above the hexagon flower
    drawEdithCrest(cv, cx, cy - (is480() ? 42 : 31), accCol, c(th.bg));

    // Hero Center Readout (configurable via cards_[0]: defaults to SPEED, can also be GEAR, RPM, etc.)
    if (cv.hit(cx - 60, cy - 30, 120, 150)) {
        int p0 = cards_[0];
        char cb[12] = "--";
        if (!v.stale && (v.has[p0] || p0 == MKP_SPEED || p0 == MKP_RPM || p0 == MKP_GEAR)) {
            if (p0 == MKP_GEAR) {
                if (v.gear == -2) strcpy(cb, "R");
                else if (v.gear == 0) strcpy(cb, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(cb, sizeof cb, "%d", v.gear);
                else strcpy(cb, "-");
            } else if (p0 == MKP_SPEED) {
                float sv = mph_ ? v.speed * 0.621371f : (float)v.speed;
                snprintf(cb, sizeof cb, "%d", (int)lroundf(sv));
            } else {
                fmtVal(cb, sizeof cb, paramValue(v, p0), paramDec(p0));
            }
        }
        const GaugeFont &heroFont = (strcmp(cb, "N") == 0 || strcmp(cb, "R") == 0 || strlen(cb) >= 4) ? font_num28 : (is480() ? font_dash_speed : font_num40);
        const GaugeFont &heroFn2  = (strcmp(cb, "N") == 0 || strcmp(cb, "R") == 0) ? font_bold : heroFont;
        int heroY = (strlen(cb) >= 4) ? (cy + 12) : (cy + (is480() ? 18 : 15));
        uint16_t haloCol = shift ? c(th.bad) : accCol;
        uint16_t coreCol = isLight ? c(th.txt) : 0xFFFF;
        if (!isLight) {
            // black edge first; the 1px accent ring must land on top of it
            cv.textOutline(heroFn2, cx, heroY, cb, coreCol, c(0x000000), ALIGN_CENTER, 2, 255, false);
            cv.textOutline(heroFn2, cx, heroY, cb, coreCol, haloCol, ALIGN_CENTER, 1, 71, false);
        } else {
            cv.text(heroFn2, cx, heroY, cb, coreCol, ALIGN_CENTER);
        }

        // Hero unit ("km/h" or selected parameter's unit)
        const char *u0 = (p0 == MKP_SPEED) ? (mph_ ? "mph" : "km/h")
                       : (p0 == MKP_GEAR)  ? "GEAR"
                       : paramUnit(p0);
        cv.text(font_bold, cx, cy + (is480() ? 46 : 37), u0, c(th.txt), ALIGN_CENTER);

        // Inner bar scale caption (avoid duplicating hero unit when pInner != SPEED/GEAR)
        const char *uIn = (pInner == MKP_SPEED || pInner == MKP_GEAR) ? (mph_ ? "x2" : "x3") : kMeta[pInner].name;
        if (!uIn || !uIn[0]) uIn = mph_ ? "x2" : "x3";
        cv.text(font_small, cx, cy + (is480() ? 72 : 56), uIn, c(th.lab), ALIGN_CENTER);
        cv.text(font_small, cx, cy + (is480() ? 106 : 80), "x1000/RPM", c(th.txt), ALIGN_CENTER);
    }

    // Engine Warm-Up Guard badge in bottom-left corner (auto Water + Oil 015C)
    {
        bool wOil = false;
        float wC = 0.0f;
        const int wyWarm = is480() ? 264 : 196;
        if (warmGuard_ && !v.stale && warmTempState(v, wOil, wC) && wC < (float)warmTargetC_ && cv.hit(4, wyWarm, 100, 22)) {
            bool coldRev = (coldRevRpm_ > 0 && wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_);
            if (!coldRev || ((nowMs / 250) % 2) == 0) {
                char wb[16];
                if (coldRev) snprintf(wb, sizeof wb, "COLD <%.1fK", (double)(coldRevRpm_ / 1000.0f));
                else snprintf(wb, sizeof wb, "%s %d%s", wOil ? "OIL" : "WARM",
                              (int)lroundf(fahr_ ? cToF(wC) : wC), fahr_ ? "F" : "C");
                cv.text(font_small, 6, wyWarm + 16, wb, c(0x38BDF8));
            }
        }
    }

    // 7) Right Wing 4-row telemetry readouts (curve-following margins so labels never touch borders!)
    static const char *const kWingNames[MKP_COUNT] = {
        "SPEED", "TACHO", "WATER T.", "INTAKE T.", "OIL T.", "AMBIENT", "VOLT",
        "THROTTLE", "LOAD", "TU/INMF", "TU/INMF", "MAF", "TIMING", "ECO", "AFR", "GEAR",
        "HV SOC", "HV KW", "HV dV", "DPF SOOT", "DPF P", "DPF TMP", "IC TEMP", "ATF TMP", "FUEL", "RANGE"
    };
    for (int i = 0; i < 4; i++) {
        int ry = wy + i * rowH;
        if (!cv.hit(is480() ? 250 : 178, ry, W - (is480() ? 250 : 178), rowH)) continue;

        // Compute exact curve-following left & right safe X bounds at the label band and value band
        int maxBezelX = cx + (is480() ? 52 : 40);
        for (int y = ry + 4; y <= ry + 18; y += 2) {
            int dy = y - cy;
            int sq = rBezel * rBezel - dy * dy;
            if (sq > 0) {
                int xl = cx + (int)ceilf(sqrtf((float)sq));
                if (xl > maxBezelX) maxBezelX = xl;
            }
        }
        int lx = maxBezelX + (is480() ? 8 : 5); // clean margin from circular bezel

        int minRightLbl = W - 10, minRightVal = W - 10;
        for (int y = ry + 4; y <= ry + 18; y += 3) {
            int dy = y - cy;
            int xr = (int)floorf(wingEdge - (float)(dy * dy) / wingCurveDen) - 6;
            if (xr < minRightLbl) minRightLbl = xr;
        }
        for (int y = ry + (is480() ? 24 : 18); y <= ry + (is480() ? 56 : 42); y += 3) {
            int dy = y - cy;
            int xr = (int)floorf(wingEdge - (float)(dy * dy) / wingCurveDen) - 7;
            if (xr < minRightVal) minRightVal = xr;
        }

        uint16_t lblCol  = rowTiled[i] ? c(0xffffff) : c(th.txt);
        uint16_t unitCol = rowTiled[i] ? c(0xebeff5) : c(th.lab);
        int valY = ry + (is480() ? 56 : 41);
        const int lblY = ry + (is480() ? 18 : 14);
        const GaugeFont &wingValFont = is480() ? font_num40 : font_num28;

        if (i == 0) {
            cv.text(font_label, lx, lblY, "TACHO", lblCol);
            cv.text(font_small, minRightLbl, lblY, "RPM", unitCol, ALIGN_RIGHT);
            char rb[10];
            if (v.stale) strcpy(rb, "--");
            else snprintf(rb, sizeof rb, "%d", (v.rpm / 10) * 10);
            uint16_t vCol = v.stale ? c(rowTiled[0] ? 0xdbe4f0 : th.dimV) : (rowTiled[0] ? c(0xffffff) : c(rowParamCol[0]));
            if (!isLight && !v.stale) cv.text(wingValFont, minRightVal + 1, valY + 1, rb, 0x0000, ALIGN_RIGHT);
            cv.text(wingValFont, minRightVal, valY, rb, vCol, ALIGN_RIGHT);
        } else {
            int p = cards_[i];
            float val = paramValue(v, p);
            uint32_t col = rowParamCol[i];
            const char *wName = (p >= 0 && p < MKP_COUNT) ? kWingNames[p] : paramName(p);
            const char *wUnit = (p == MKP_GEAR) ? "POS" : paramUnit(p);

            int unitW = cv.textWidth(font_small, wUnit);
            int availW = minRightLbl - lx - unitW - 4;
            if (cv.textWidth(font_label, wName) <= availW) {
                cv.text(font_label, lx, lblY, wName, lblCol);
            } else {
                cv.text(font_small, lx, lblY, paramName(p), lblCol);
            }
            cv.text(font_small, minRightLbl, lblY, wUnit, unitCol, ALIGN_RIGHT);

            char vb[16];
            if (v.stale && p != MKP_GEAR) strcpy(vb, "--");
            else if (p == MKP_GEAR) {
                if (v.stale) strcpy(vb, "-");
                else if (v.gear == -2) strcpy(vb, "R");
                else if (v.gear == 0) strcpy(vb, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(vb, sizeof vb, "%d", v.gear);
                else strcpy(vb, "-");
            }
            else if (!v.has[p] && p != MKP_SPEED && p != MKP_RPM) strcpy(vb, "--");
            else if (p == MKP_BATT || p == MKP_AFR) snprintf(vb, sizeof vb, "%.1f", (double)val);
            else if (p == MKP_BOOST) fmtVal(vb, sizeof vb, val, paramDec(p));
            else snprintf(vb, sizeof vb, "%d", (int)lroundf(val));

            uint16_t vCol = (v.stale || (!v.has[p] && p != MKP_SPEED && p != MKP_RPM && p != MKP_GEAR))
                ? c(rowTiled[i] ? 0xdbe4f0 : th.dimV)
                : (rowTiled[i] ? c(col == th.warn ? 0xffe600 : 0xffffff) : c(col));
            if (!isLight) cv.text(wingValFont, minRightVal + 1, valY + 1, vb, 0x0000, ALIGN_RIGHT);
            cv.text(wingValFont, minRightVal, valY, vb, vCol, ALIGN_RIGHT);
        }
    }
}

namespace {
inline uint8_t jdmGlyphRow(char ch, int r) {
    switch (ch) {
        case '0': { static const uint8_t g[5] = {7,5,5,5,7}; return g[r]; }
        case '1': { static const uint8_t g[5] = {2,6,2,2,7}; return g[r]; }
        case '2': { static const uint8_t g[5] = {7,1,7,4,7}; return g[r]; }
        case '3': { static const uint8_t g[5] = {7,1,7,1,7}; return g[r]; }
        case '4': { static const uint8_t g[5] = {5,5,7,1,1}; return g[r]; }
        case '5': { static const uint8_t g[5] = {7,4,7,1,7}; return g[r]; }
        case '6': { static const uint8_t g[5] = {7,4,7,5,7}; return g[r]; }
        case '7': { static const uint8_t g[5] = {7,1,1,1,1}; return g[r]; }
        case '8': { static const uint8_t g[5] = {7,5,7,5,7}; return g[r]; }
        case '9': { static const uint8_t g[5] = {7,5,7,1,7}; return g[r]; }
        case 'A': { static const uint8_t g[5] = {2,5,7,5,5}; return g[r]; }
        case 'B': { static const uint8_t g[5] = {6,5,6,5,6}; return g[r]; }
        case 'C': { static const uint8_t g[5] = {7,4,4,4,7}; return g[r]; }
        case 'D': { static const uint8_t g[5] = {6,5,5,5,6}; return g[r]; }
        case 'E': { static const uint8_t g[5] = {7,4,6,4,7}; return g[r]; }
        case 'F': { static const uint8_t g[5] = {7,4,6,4,4}; return g[r]; }
        case 'G': { static const uint8_t g[5] = {7,4,5,5,7}; return g[r]; }
        case 'H': { static const uint8_t g[5] = {5,5,7,5,5}; return g[r]; }
        case 'I': { static const uint8_t g[5] = {7,2,2,2,7}; return g[r]; }
        case 'K': { static const uint8_t g[5] = {5,5,6,5,5}; return g[r]; }
        case 'L': { static const uint8_t g[5] = {4,4,4,4,7}; return g[r]; }
        case 'M': { static const uint8_t g[5] = {5,7,5,5,5}; return g[r]; }
        case 'N': { static const uint8_t g[5] = {5,7,7,5,5}; return g[r]; }
        case 'O': { static const uint8_t g[5] = {7,5,5,5,7}; return g[r]; }
        case 'P': { static const uint8_t g[5] = {7,5,7,4,4}; return g[r]; }
        case 'R': { static const uint8_t g[5] = {7,5,6,5,5}; return g[r]; }
        case 'S': { static const uint8_t g[5] = {7,4,7,1,7}; return g[r]; }
        case 'T': { static const uint8_t g[5] = {7,2,2,2,2}; return g[r]; }
        case 'V': { static const uint8_t g[5] = {5,5,5,5,2}; return g[r]; }
        case '.': { static const uint8_t g[5] = {0,0,0,0,2}; return g[r]; }
        case '-': { static const uint8_t g[5] = {0,0,7,0,0}; return g[r]; }
        case '+': { static const uint8_t g[5] = {0,2,7,2,0}; return g[r]; }
        case '/': { static const uint8_t g[5] = {1,1,2,4,4}; return g[r]; }
        case '%': { static const uint8_t g[5] = {5,1,2,4,5}; return g[r]; }
        default:  return 0;
    }
}

void jdmPxText(Canvas &cv, const char *str, int lx, int ly, int s, uint16_t col, uint8_t align, bool hiRes) {
    int len = (int)strlen(str);
    int cw = 4 * s;
    int tw = len * cw - s;
    int sx = (align == ALIGN_CENTER) ? (lx - tw / 2) : (align == ALIGN_RIGHT ? (lx - tw) : lx);
    const int mx = hiRes ? 3 : 2;
    const int myNum = hiRes ? 5 : 2;
    const int myDen = hiRes ? 2 : 1;
    for (int i = 0; i < len; i++) {
        char ch = str[i];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        for (int r = 0; r < 5; r++) {
            uint8_t row = jdmGlyphRow(ch, r);
            for (int bit = 0; bit < 3; bit++) {
                if ((row >> (2 - bit)) & 1) {
                    int rx = (sx + bit * s) * mx;
                    int ry = ((ly + r * s) * myNum) / myDen;
                    int ry2 = (((ly + (r + 1) * s) * myNum) / myDen);
                    cv.fillRect(rx, ry, s * mx, ry2 - ry, col);
                }
            }
        }
        sx += cw;
    }
}

void jdm7SegNum(Canvas &cv, int val, int rightLx, int ly, int w, int h, int t, int gap, uint16_t colOn, uint16_t colOff, bool valid, bool hiRes) {
    static const uint8_t SEG7[10] = {0x7E,0x30,0x6D,0x79,0x33,0x5B,0x5F,0x70,0x7F,0x7B};
    char buf[8];
    if (!valid) snprintf(buf, sizeof buf, "---");
    else snprintf(buf, sizeof buf, "%d", val < 0 ? 0 : val);
    int len = (int)strlen(buf);
    int x = rightLx - len * (w + gap) + gap;
    int mh = h / 2;
    const int mx = hiRes ? 3 : 2;
    const int myNum = hiRes ? 5 : 2;
    const int myDen = hiRes ? 2 : 1;
    for (int i = 0; i < len; i++) {
        uint8_t mask = (buf[i] >= '0' && buf[i] <= '9') ? SEG7[buf[i] - '0'] : 0x01;
        auto seg = [&](bool on, int sx, int sy, int sw, int sh) {
            int ry0 = (sy * myNum) / myDen;
            int ry1 = ((sy + sh) * myNum) / myDen;
            cv.fillRect(sx * mx, ry0, sw * mx, ry1 - ry0, on ? colOn : colOff);
        };
        seg((mask & 64) != 0, x + t,     ly,                    w - 2 * t, t);
        seg((mask & 32) != 0, x + w - t, ly + t,                t, mh - t - 1);
        seg((mask & 16) != 0, x + w - t, ly + mh + 1,           t, mh - t - 1);
        seg((mask & 8)  != 0, x + t,     ly + h - t,            w - 2 * t, t);
        seg((mask & 4)  != 0, x,         ly + mh + 1,           t, mh - t - 1);
        seg((mask & 2)  != 0, x,         ly + t,                t, mh - t - 1);
        seg((mask & 1)  != 0, x + t,     ly + mh - (t / 2),     w - 2 * t, t);
        x += w + gap;
    }
}
} // namespace

void MockupUI::drawDriveJdm80s(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const bool hr = is480();
    const int W = uiW();
    const int H = hr ? 290 : 224;
    auto jx = [&](int v0) { return hr ? (v0 * 3) / 2 : v0; };
    auto jy = [&](int v0) { return hr ? (v0 * 5) / 4 : v0; };

    if (cv.hit(0, 0, W, H)) {
        cv.fillRect(0, 0, W, H, c(0x05080A));
        uint16_t scanCol = c(0x090E12);
        for (int y = 0; y < H; y += 4) cv.fillRect(0, y, W, 2, scanCol);
    }

    const int maxRpm = rpmScale_;
    const float rpmFrac = (!v.stale && maxRpm > 0) ? clampf((float)v.rpm / (float)maxRpm, 0.0f, 1.0f) : 0.0f;

    // 1. Classic 80s rising-then-flat 24-bar RPM curve (top)
    if (cv.hit(jx(14), jy(12), jx(296), jy(74))) {
        const int bars = 24;
        const int lit = (int)lroundf(rpmFrac * bars);
        const int shiftBar = clampi((int)lroundf(((float)shiftRpm_ / (float)maxRpm) * bars), 14, 22);
        const int warnBar = shiftBar - 3;
        for (int i = 0; i < bars; i++) {
            int bx = 8 + i * 6;
            int rise = (i < 9) ? (int)lroundf((9 - i) * 2.0f) : 0;
            int by = 6 + rise;
            int bh = 15 - (rise / 3);
            uint16_t col = c(0x112224);
            if (i < lit) {
                if (i >= shiftBar) col = c(0xFF334B);
                else if (i >= warnBar) col = c(0xFF9F1C);
                else col = c(0x2EE6A6);
            }
            cv.fillRect(bx * (hr ? 3 : 2), (by * (hr ? 5 : 2)) / (hr ? 2 : 1), hr ? 12 : 8, (bh * (hr ? 5 : 2)) / (hr ? 2 : 1), col);
        }
        char maxLbl[6]; snprintf(maxLbl, sizeof maxLbl, "%dK", maxRpm / 1000);
        jdmPxText(cv, "0",    8,  34, 1, c(0x4B6366), ALIGN_LEFT, hr);
        jdmPxText(cv, "2",   44,  25, 1, c(0x4B6366), ALIGN_LEFT, hr);
        jdmPxText(cv, "4",   92,  23, 1, c(0x4B6366), ALIGN_LEFT, hr);
        jdmPxText(cv, maxLbl, 141, 23, 1, c(0xFF334B), ALIGN_LEFT, hr);
    }

    // 2. Big 7-Segment SPEED (left-center)
    if (cv.hit(jx(8), jy(82), jx(190), jy(96))) {
        int dispSpd = mph_ ? (int)lroundf((float)v.speed * 0.621371f) : v.speed;
        jdm7SegNum(cv, dispSpd, 94, 43, 18, 33, 3, 4, c(0x2EE6A6), c(0x0D1C1C), !v.stale, hr);
        jdmPxText(cv, mph_ ? "MPH" : "KM/H", 94, 80, 1, c(0x6EE7B7), ALIGN_RIGHT, hr);
    }

    // 3. GEAR Box + COOL TEMP VFD Module (right)
    if (cv.hit(jx(200), jy(82), jx(114), jy(96))) {
        // Gear Box
        cv.fillRect(jx(204), jy(84), jx(54), jy(86), c(0x0B141A));
        cv.fillRect(jx(204), jy(84), jx(54), 2, c(0x1B3B3A));
        cv.fillRect(jx(204), jy(168), jx(54), 2, c(0x1B3B3A));
        char gBuf[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) snprintf(gBuf, sizeof gBuf, "R");
            else if (v.gear == 0) snprintf(gBuf, sizeof gBuf, "N");
            else if (v.gear > 0) snprintf(gBuf, sizeof gBuf, "%d", v.gear);
        }
        jdmPxText(cv, gBuf, 115, 49, 4, c(0xFFBE0B), ALIGN_CENTER, hr);
        jdmPxText(cv, "GEAR", 115, 76, 1, c(0x587275), ALIGN_CENTER, hr);

        // COOL TEMP VFD Module
        bool hasCool = !v.stale && v.has[MKP_COOL];
        float coolC = hasCool ? v.val[MKP_COOL] : 0.0f;
        bool wOil = false;
        float wC = 0.0f;
        bool hasWarm = !v.stale && warmTempState(v, wOil, wC);
        bool coolHot = hasCool && (coolC >= (float)(alertTemp_ - 8) || coolC >= 102.0f);
        bool coldWarm = warmGuard_ && hasWarm && (wC < (float)warmTargetC_);
        bool coldRev  = coldWarm && coldRevRpm_ > 0 && (wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_);
        cv.fillRect(jx(266), jy(84), jx(42), jy(86), c(0x0B141A));
        uint16_t coolBorder = coolHot ? c(0x7F1D1D) : (coldWarm ? c(0x0284C7) : c(0x1B3B3A));
        cv.fillRect(jx(266), jy(84), jx(42), 2, coolBorder);
        cv.fillRect(jx(266), jy(168), jx(42), 2, coolBorder);
        const char *cLbl = coldRev ? (((nowMs / 250) % 2) == 0 ? "REV!" : "COLD") : (coldWarm ? "WARM" : "COOL");
        uint16_t cLblCol = coolHot ? c(0xFF334B) : (coldWarm ? c(0x38BDF8) : c(0x6EE7B7));
        jdmPxText(cv, cLbl, 143, 45, 1, cLblCol, ALIGN_CENTER, hr);

        int tLit = hasCool ? clampi((int)lroundf(((coolC - 60.0f) / 55.0f) * 5.0f), 1, 5) : 0;
        for (int i = 0; i < 5; i++) {
            uint16_t sc = c(0x122124);
            if (i < tLit) sc = (i >= 4) ? c(0xFF334B) : (i >= 3 ? c(0xFFBE0B) : c(0x2EE6A6));
            cv.fillRect(jx(274), ((69 - i * 4) * (hr ? 5 : 2)) / (hr ? 2 : 1), jx(26), hr ? 8 : 6, sc);
        }
        char cBuf[8];
        const char *tu = fahr_ ? "F" : "C";
        if (hasCool) snprintf(cBuf, sizeof cBuf, "%d%s", (int)lroundf(fahr_ ? cToF(coolC) : coolC), tu);
        else snprintf(cBuf, sizeof cBuf, "--%s", tu);
        jdmPxText(cv, cBuf, 144, 76, 1, coolHot ? c(0xFF334B) : c(0xE2E8F0), ALIGN_CENTER, hr);
    }

    // 4. Bottom VFD telemetry bar
    if (cv.hit(jx(16), jy(182), jx(288), jy(38))) {
        cv.fillRect(jx(16), jy(184), jx(288), jy(34), c(0x0C151A));
        cv.fillRect(jx(16), jy(184), jx(288), 2, c(0x193336));

        char rBuf[12];
        if (!v.stale) snprintf(rBuf, sizeof rBuf, "RPM %d", (v.rpm / 10) * 10);
        else snprintf(rBuf, sizeof rBuf, "RPM ---");
        jdmPxText(cv, rBuf, 13, 98, 1, c(0x2EE6A6), ALIGN_LEFT, hr);

        char mBuf[14];
        if (!v.stale && v.has[MKP_BOOST]) {
            float b = paramValue(v, MKP_BOOST);
            snprintf(mBuf, sizeof mBuf, boostPsi_ ? "PSI %+.0f" : "BST %+.1f", (double)b);
        } else if (!v.stale && v.has[MKP_LOAD]) {
            snprintf(mBuf, sizeof mBuf, "LD %d%%", (int)lroundf(v.val[MKP_LOAD]));
        } else {
            snprintf(mBuf, sizeof mBuf, "BST ---");
        }
        jdmPxText(cv, mBuf, 85, 98, 1, c(0x94A3B8), ALIGN_CENTER, hr);

        char vBuf[10];
        bool hasBatt = !v.stale && v.has[MKP_BATT];
        bool lowB = hasBatt && v.val[MKP_BATT] < lowVolt_;
        if (hasBatt) snprintf(vBuf, sizeof vBuf, "%.1fV", (double)v.val[MKP_BATT]);
        else snprintf(vBuf, sizeof vBuf, "--.-V");
        jdmPxText(cv, vBuf, 147, 98, 1, lowB ? c(0xFF334B) : c(0xFFBE0B), ALIGN_RIGHT, hr);
    }
}

void MockupUI::drawDriveApex(Canvas &cv, const MkView &v, uint32_t nowMs) {
    // OUTRUN NIGHT (#3): Palette32+RLE synthwave skyline/highway + animated road + JDM tail sprite + 4 swappable slots
    const int W = 320;
    const int fy = 218;
    const int maxRpm = (rpmScale_ > 0) ? rpmScale_ : 7000;
    const float rpmFrac = (!v.stale) ? clampf((float)v.rpm / (float)maxRpm, 0.0f, 1.0f) : 0.0f;
    const bool isShift = (!v.stale && v.rpm >= shiftRpm_);
    const bool flash   = isShift && (((nowMs / 105) % 2) == 0);

    // 1. Pre-rendered 32-color Bayer-dithered background plate (26.8 KB RLE)
#if !defined(EDITH_OPEN_BUILD)
    blitRleSkin(cv, kOutrunPal, kOutrunRowOff, kOutrunRle, fy);
#endif

    // Speed-synced road phase & braking detection
    static float s_roadZ = 0.0f;
    static uint32_t s_prevMs = 0;
    static float s_prevSpd = 0.0f;
    float dt = (s_prevMs > 0 && nowMs > s_prevMs && nowMs - s_prevMs < 500)
        ? (float)(nowMs - s_prevMs) / 1000.0f : 0.033f;
    s_prevMs = nowMs;
    float spdNow = v.stale ? 0.0f : (float)v.speed;
    bool braking = !v.stale && (spdNow + 0.6f < s_prevSpd);
    s_prevSpd = spdNow;
    s_roadZ = fmodf(s_roadZ + (spdNow / 200.0f) * dt * 2.2f, 1.0f);

    // 2. Animated perspective highway dashes & glowing roadside posts
    if (cv.hit(0, 86, W, 86)) {
        for (int i = 0; i < 8; i++) {
            float z = fmodf((float)i / 8.0f + s_roadZ, 1.0f);
            float p0 = z * z;
            float z1 = z + 0.065f;
            float p1 = (z1 > 1.0f) ? 1.0f : (z1 * z1);
            int y0 = 87 + (int)lroundf(p0 * 84.0f);
            int y1 = 87 + (int)lroundf(p1 * 84.0f);
            if (y1 <= y0) continue;
            int dw = 2 + (int)lroundf(p0 * 6.0f);
            cv.fillRect(160 - dw / 2, y0, dw, (y1 - y0 < 2) ? 2 : (y1 - y0), c(flash ? 0xFF3366 : 0xFFE65C));

            int hw0 = 12 + (int)lroundf(p0 * 150.0f);
            int ps = 1 + (int)lroundf(p0 * 3.0f);
            uint16_t postCol = c((i % 2 == 0) ? 0x00F0FF : 0xFF44AA);
            cv.fillRect(160 - hw0 - ps - 2, y0, ps, ps + 1, postCol);
            cv.fillRect(160 + hw0 + 2, y0, ps, ps + 1, postCol);
        }
    }

    // 3. 16-bit Pixel JDM Widebody Rear Car Sprite (GT wing + brake lights + twin exhaust flames)
    const int bob = (spdNow > 20.0f) ? (((nowMs / 180) % 2) == 0 ? 0 : 1) : 0;
    const int cx = 160, cy = 132 + bob;
    if (cv.hit(cx - 30, cy - 14, 60, 56)) {
        cv.blendRect(cx - 28, cy + 28, 56, 6, 0x0000, 175);
        cv.fillRect(cx - 26, cy + 16, 10, 14, c(0x08090E));
        cv.fillRect(cx + 16, cy + 16, 10, 14, c(0x08090E));
        cv.fillRect(cx - 24, cy + 18, 48, 8, c(0x181D2C));
        cv.fillRect(cx - 18, cy + 22, 5, 4, c(0x7A88A2));
        cv.fillRect(cx + 13, cy + 22, 5, 4, c(0x7A88A2));
        cv.fillRect(cx - 27, cy + 4, 54, 15, c(0x2B3858));
        cv.fillRect(cx - 23, cy + 2, 46, 8, c(0x3F537E));
        cv.fillRect(cx - 17, cy - 8, 34, 11, c(0x0E1526));
        cv.fillRect(cx - 15, cy - 6, 30, 3, c(0x23365A));
        // GT Wing
        cv.fillRect(cx - 20, cy - 10, 3, 12, c(0x101420));
        cv.fillRect(cx + 17, cy - 10, 3, 12, c(0x101420));
        cv.fillRect(cx - 25, cy - 12, 50, 3, c(0x00E8FF));
        cv.fillRect(cx - 24, cy - 11, 48, 2, c(0x111828));
        // Taillights / Brake glow
        uint16_t tl = c(braking ? 0xFF1828 : 0xC8182E);
        uint16_t th = c(braking ? 0xFFA0A8 : 0xFF5566);
        cv.fillRect(cx - 22, cy + 9, 13, 5, tl);
        cv.fillRect(cx + 9,  cy + 9, 13, 5, tl);
        cv.fillRect(cx - 20, cy + 10, 5, 2, th);
        cv.fillRect(cx + 15, cy + 10, 5, 2, th);
        if (braking) {
            cv.blendRect(cx - 26, cy + 7, 20, 9, c(0xFF1828), 110);
            cv.blendRect(cx + 6,  cy + 7, 20, 9, c(0xFF1828), 110);
        }
        cv.fillRect(cx - 6, cy + 11, 12, 5, c(0xDFE8F2));
        // Twin exhaust backfire flames at SHIFT RPM
        if (isShift) {
            int fl = 7 + (int)((nowMs / 45) % 8);
            const int ex[2] = { cx - 16, cx + 15 };
            for (int e = 0; e < 2; e++) {
                cv.fillRect(ex[e] - 3, cy + 25, 6, (fl * 4) / 5, c(flash ? 0xFF6600 : 0x00E8FF));
                cv.fillRect(ex[e] - 2, cy + 24, 4, (fl * 3) / 5, c(0xFFF044));
                cv.fillRect(ex[e] - 1, cy + 24, 2, 3, 0xFFFF);
            }
        }
    }

    // 4. Stepped 24-block Pixel RPM bar in upper sky
    if (cv.hit(6, 5, 308, 16)) {
        const int segs = 24;
        const int lit = (int)lroundf(rpmFrac * (float)segs);
        for (int i = 0; i < segs; i++) {
            int bx = 8 + (i * 304) / segs;
            uint16_t col = c(0x141C32);
            if (i < lit) {
                col = c((i >= 20) ? 0xFF2E63 : (i >= 15 ? 0xFFB000 : (i >= 9 ? 0x00F0FF : 0x2EE6A6)));
            }
            cv.fillRect(bx, 7, 10, 10, col);
        }
    }

    // 5. Upper-sky hero SPEED, RPM/SHIFT, and GEAR
    if (cv.hit(0, 18, W, 52)) {
        char sb[10];
        if (!v.stale) snprintf(sb, sizeof sb, "%d", mph_ ? (int)lroundf((float)v.speed * 0.621371f) : v.speed);
        else strcpy(sb, "---");
        cv.text(font_num28, 19, 53, sb, c(0xFF2E88));
        cv.text(font_num28, 18, 52, sb, 0xFFFF);
        cv.text(font_small, 20, 65, mph_ ? "MPH" : "KM/H", c(0x00E8FF));

        if (isShift && flash) {
            cv.text(font_bold, 160, 35, "SHIFT!", c(0xFF3864), ALIGN_CENTER);
        } else {
            char rb[16];
            if (!v.stale) snprintf(rb, sizeof rb, "RPM %d", (v.rpm / 10) * 10);
            else strcpy(rb, "RPM ----");
            cv.text(font_small, 160, 35, rb, c(0xFFE65C), ALIGN_CENTER);
        }

        char gb[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) strcpy(gb, "R");
            else if (v.gear == 0) strcpy(gb, "N");
            else if (v.gear > 0) snprintf(gb, sizeof gb, "%d", v.gear);
        }
        cv.text(font_bold, 266, 51, "G", c(0xFF4FD8), ALIGN_RIGHT);
        cv.text(font_num28, 303, 53, gb, c(0x9A2A00), ALIGN_RIGHT);
        cv.text(font_num28, 302, 52, gb, c(0xFFE65C), ALIGN_RIGHT);
    }

    // 6. Bottom 4 swappable recessed telemetry slots (cards_[1..4])
    static const int ox[4] = { 4, 83, 162, 241 };
    static const uint32_t oCol[4] = { 0x00F0FF, 0xFF4FD8, 0xFFE65C, 0x2EE6A6 };
    const MkTheme &th = T();
    if (cv.hit(0, 176, W, 42)) {
        for (int i = 0; i < 4; i++) {
            int bx = ox[i];
            int p = cards_[i + 1];
            bool ok = !v.stale && v.has[p];
            uint32_t z = ok ? paramColor(v, p, v.val[p]) : th.acc;
            uint16_t vc = c((z == th.bad) ? 0xFF3850 : ((z == th.warn) ? 0xFFB000 : oCol[i]));
            cv.text(font_small, bx + 6, 190, paramName(p), c(0x95A8C8));
            if (!ok) {
                cv.text(font_bold, bx + 37, 210, "--", c(0x5A6A82), ALIGN_CENTER);
            } else {
                char vb[14];
                fmtVal(vb, sizeof vb, paramValue(v, p), paramDec(p));
                cv.text(font_bold, bx + 37, 210, vb, vc, ALIGN_CENTER);
            }
        }
    }

    if (isShift && flash) {
        cv.strokeRect(0, 0, W, fy, c(0xFF2E63), 3);
    }
}

#if !defined(EDITH_DEMO_BUILD)
static void r34BlitAlphaIcon(Canvas &cv, const uint8_t *alpha32x20, int x0, int y0, uint16_t col) {
    if (!cv.hit(x0, y0, 32, 20)) return;
    int rStart = (cv.y0 > y0) ? (cv.y0 - y0) : 0;
    int rEnd   = (cv.y0 + cv.h < y0 + 20) ? (cv.y0 + cv.h - y0) : 20;
    for (int r = rStart; r < rEnd; r++) {
        for (int cx = 0; cx < 32; cx++) {
            uint8_t a = pgm_read_byte(&alpha32x20[r * 32 + cx]);
            if (a > 12) cv.blendPixel(x0 + cx, y0 + r, col, a);
        }
    }
}

static void r34BlitSprite(Canvas &cv, const uint16_t *sp, int sw, int sh, int x0, int y0) {
    if (!cv.hit(x0, y0, sw, sh)) return;
    int rStart = (cv.y0 > y0) ? (cv.y0 - y0) : 0;
    int rEnd   = (cv.y0 + cv.h < y0 + sh) ? (cv.y0 + cv.h - y0) : sh;
    for (int r = rStart; r < rEnd; r++) {
        int dy = y0 + r - cv.y0;
        if (dy < 0 || dy >= cv.h) continue;
        int copyX0 = (x0 < cv.clipX0) ? cv.clipX0 : x0;
        int copyX1 = (x0 + sw > cv.clipX1) ? cv.clipX1 : (x0 + sw);
        if (copyX1 <= copyX0) continue;
        memcpy(cv.px + dy * cv.w + copyX0,
               sp + r * sw + (copyX0 - x0),
               (size_t)(copyX1 - copyX0) * sizeof(uint16_t));
    }
}

void MockupUI::drawDriveR34(Canvas &cv, const MkView &v, uint32_t nowMs) {
    // Factory BNR34 V-Spec MFD-1 (7-Row Horizontal Green Bars + 4xAA White Vector Icons + Top GEAR|RPM)
    const int W = uiW();
    const int fy = is480() ? 290 : 218;
    const uint16_t bgCol  = c(0x020304);
    const uint16_t brdCol = c(0xE0E8EC);
    const uint16_t grnCol = c(0x38C648);
    const uint16_t ylwCol = c(0xF8CE18);
    const uint16_t redCol = c(0xEE2424);
    const uint16_t txtCol = 0xFFFF;
    const uint16_t dimCol = c(0x788692);

    if (cv.hit(0, 0, W, fy)) {
        cv.fillRect(0, 0, W, fy, bgCol);
    }

    // Top Header: GEAR (left) | RPM (right)
    const int hdrH = is480() ? 42 : 32;
    if (cv.hit(0, 0, W, hdrH)) {
        cv.fillRect(2, hdrH - 1, W - 4, 1, dimCol);
        char gBuf[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) strcpy(gBuf, "R");
            else if (v.gear == 0) strcpy(gBuf, "N");
            else if (v.gear >= 1 && v.gear <= 7) snprintf(gBuf, sizeof gBuf, "%d", v.gear);
        }
        char rBuf[12] = "----";
        if (!v.stale) snprintf(rBuf, sizeof rBuf, "%d", (v.rpm / 10) * 10);
        const bool isRev = (strcmp(gBuf, "R") == 0);
        const bool hot   = !v.stale && v.rpm >= shiftRpm_;
        cv.text(font_bold, 10, is480() ? 28 : 22, gBuf, isRev ? ylwCol : (hot ? redCol : txtCol), ALIGN_LEFT);
        cv.text(font_small, 28, is480() ? 28 : 22, "GEAR", c(0xD8E0E8), ALIGN_LEFT);
        cv.text(font_num18, W - 40, is480() ? 30 : 23, rBuf, hot ? redCol : txtCol, ALIGN_RIGHT, 0, true);
        cv.text(font_small, W - 8, is480() ? 28 : 22, "RPM", c(0xD8E0E8), ALIGN_RIGHT);
    }

    struct R34Row { const char *label; uint8_t param; uint8_t iconIdx; };
    static const R34Row kRows[7] = {
        { "BOOST",    MKP_BOOST, 0 },
        { "THROTTLE", MKP_THR,   1 },
        { "LOAD",     MKP_LOAD,  2 },
        { "OIL-TEMP", MKP_OIL,   3 },
        { "W-TEMP",   MKP_COOL,  4 },
        { "AFR",      MKP_AFR,   5 },
        { "INT-TEMP", MKP_IAT,   6 }
    };

    static float    s_peak[7]   = {};
    static uint32_t s_peakAt[7] = {};

    const int xL0 = is480() ? 4 : 2;
    const int xI0 = is480() ? 118 : 82;
    const int xB0 = is480() ? 172 : 118;
    const int xV0 = is480() ? 364 : 244;
    const int rowStep = is480() ? 35 : 26;
    const int boxH    = is480() ? 32 : 24;
    const int yTop    = hdrH + 2;

    for (int i = 0; i < 7; i++) {
        const int y = yTop + i * rowStep;
        if (!cv.hit(xL0, y, W - 4, boxH)) continue;
        const R34Row &r = kRows[i];
        const int p = r.param;
        const bool ok = !v.stale && v.has[p];
        const float dispV = paramValue(v, p);
        const float minV  = kMeta[p].minV;
        const float maxV  = kMeta[p].maxV;
        const float rawV  = ok ? v.val[p] : minV;

        cv.strokeRect(xL0, y, W - 4, boxH, brdCol, 1);
        cv.fillRect(xI0, y, 1, boxH, brdCol);
        cv.fillRect(xB0, y, 1, boxH, brdCol);
        cv.fillRect(xV0, y, 1, boxH, brdCol);

        cv.text(font_small, xL0 + 5, y + (is480() ? 21 : 16), r.label, txtCol, ALIGN_LEFT);
        r34BlitAlphaIcon(cv, kR34Icons[r.iconIdx], xI0 + ((xB0 - xI0) - 32) / 2, y + (boxH - 20) / 2, txtCol);

        if (ok && maxV > minV) {
            float frac = clampf((rawV - minV) / (maxV - minV), 0.0f, 1.0f);
            if (frac >= s_peak[i] || (uint32_t)(nowMs - s_peakAt[i]) > 6000u) {
                s_peak[i]   = frac;
                s_peakAt[i] = nowMs;
            }
            const int bx0 = xB0 + 2, bx1 = xV0 - 1, innerW = bx1 - bx0;
            const int bw = (int)lroundf(frac * (float)innerW);
            const uint32_t z = paramColor(v, p, dispV);
            const uint16_t bCol = (z == T().bad) ? redCol : ((z == T().warn) ? ylwCol : grnCol);
            if (bw > 0) {
                cv.fillRect(bx0, y + 2, bw, boxH - 4, bCol);
                cv.fillRect(bx0 + bw - 1, y + 2, 2, boxH - 4, txtCol);
            }
            const int px = bx0 + (int)lroundf(s_peak[i] * (float)(innerW - 2));
            if (px > bx0 + bw + 3) {
                cv.fillRect(px, y + 2, 2, boxH - 4, txtCol);
            }
        } else {
            s_peak[i] = 0.0f;
        }

        const char *uStr = paramUnit(p);
        if (p == MKP_AFR) uStr = ":1";
        cv.text(font_small, W - 8, y + (is480() ? 21 : 16), uStr, brdCol, ALIGN_RIGHT);
        char vb[14] = "---";
        if (ok) fmtVal(vb, sizeof vb, dispV, paramDec(p));
        const uint32_t vc = ok ? paramColor(v, p, dispV) : 0x788692;
        const uint16_t valCol = (vc == T().bad) ? redCol : ((vc == T().warn) ? ylwCol : (ok ? txtCol : dimCol));
        cv.text(font_bold, W - (is480() ? 42 : 30), y + (is480() ? 21 : 16), vb, valCol, ALIGN_RIGHT, 0, true);
    }
}

void MockupUI::drawDriveMfdArc(Canvas &cv, const MkView &v, uint32_t nowMs) {
    // MFD-3: 6 Brushed-Silver Semi-Circular Arc Gauges (reusable 96x48 sprite template)
    (void)nowMs;
    const int W = uiW();
    const int fy = is480() ? 290 : 218;
    const uint16_t bgCol  = c(0x020304);
    const uint16_t cardBg = c(0x080A0C);
    const uint16_t rimCol = c(0x69727C);
    const uint16_t redCol = c(0xF22A2A);
    const uint16_t txtCol = 0xFFFF;
    const uint16_t dimCol = c(0xC8D2DA);

    if (cv.hit(0, 0, W, fy)) cv.fillRect(0, 0, W, fy, bgCol);

    const int hdrH = is480() ? 42 : 32;
    if (cv.hit(0, 0, W, hdrH)) {
        cv.fillRect(2, hdrH - 1, W - 4, 1, c(0x788692));
        char gBuf[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) strcpy(gBuf, "R");
            else if (v.gear == 0) strcpy(gBuf, "N");
            else if (v.gear >= 1 && v.gear <= 7) snprintf(gBuf, sizeof gBuf, "%d", v.gear);
        }
        char rBuf[12] = "----";
        if (!v.stale) snprintf(rBuf, sizeof rBuf, "%d", (v.rpm / 10) * 10);
        cv.text(font_bold, 10, is480() ? 28 : 22, gBuf, strcmp(gBuf, "R") == 0 ? c(0xF8CE18) : txtCol, ALIGN_LEFT);
        cv.text(font_small, 28, is480() ? 28 : 22, "GEAR", dimCol, ALIGN_LEFT);
        cv.text(font_num18, W - 40, is480() ? 30 : 23, rBuf, txtCol, ALIGN_RIGHT, 0, true);
        cv.text(font_small, W - 8, is480() ? 28 : 22, "RPM", dimCol, ALIGN_RIGHT);
    }

    // 6 swappable slots: cards_[0..4] + OIL (or fallback BATT)
    const int slotP[6] = {
        cards_[0], cards_[1], cards_[2],
        cards_[3], cards_[4], (cards_[0] == MKP_OIL ? MKP_LOAD : MKP_OIL)
    };
    const int cw = is480() ? 154 : 102;
    const int ch = is480() ? 116 : 87;
    const int gap = 4;
    const int xStart = is480() ? 5 : 3;
    const int yStart = hdrH + 5;

    for (int i = 0; i < 6; i++) {
        const int x0 = xStart + (i % 3) * (cw + gap);
        const int y0 = yStart + (i / 3) * (ch + gap);
        if (!cv.hit(x0, y0, cw, ch)) continue;

        const int p = slotP[i];
        const bool ok = !v.stale && (v.has[p] || p == MKP_SPEED || p == MKP_RPM);
        const float minV = (p == MKP_RPM) ? 0.0f : kMeta[p].minV;
        const float maxV = (p == MKP_RPM) ? (float)rpmScale_ : kMeta[p].maxV;
        const bool redline = (p == MKP_COOL || p == MKP_OIL || p == MKP_BOOST || p == MKP_RPM || p == MKP_DPF_TMP);

        cv.fillRect(x0, y0, cw, ch, cardBg);
        cv.strokeRect(x0, y0, cw, ch, rimCol, 1);

        const int ax = x0 + (cw - 96) / 2;
        const int ay = y0 + (is480() ? 28 : 18);
        r34BlitSprite(cv, redline ? kR34ArcSilverRed : kR34ArcSilver, 96, 48, ax, ay);

        if (ok && maxV > minV) {
            float rawBar = (p == MKP_RPM) ? (float)v.rpm : ((p == MKP_SPEED) ? (float)v.speed : v.val[p]);
            float frac = clampf((rawBar - minV) / (maxV - minV), 0.0f, 1.0f);
            float cx = (float)(ax + 48), cy = (float)(ay + 45);
            float rad = (180.0f + frac * 180.0f) * (3.14159265f / 180.0f);
            float ca = cosf(rad), sa = sinf(rad), px = -sa, py = ca;
            cv.fillTriangle(cx + ca * 26.0f + px * 2.6f, cy + sa * 26.0f + py * 2.6f,
                            cx + ca * 26.0f - px * 2.6f, cy + sa * 26.0f - py * 2.6f,
                            cx + ca * 42.0f, cy + sa * 42.0f, redCol);
        }

        char loB[8], hiB[8], vb[12] = "--";
        float loV = (fahr_ && isTempParam(p)) ? cToF(minV) : ((boostPsi_ && p == MKP_BOOST) ? minV * 14.5038f : minV);
        float hiV = (fahr_ && isTempParam(p)) ? cToF(maxV) : ((boostPsi_ && p == MKP_BOOST) ? maxV * 14.5038f : maxV);
        snprintf(loB, sizeof loB, "%.0f", (double)loV);
        snprintf(hiB, sizeof hiB, "%.0f", (double)hiV);
        if (ok) {
            if (p == MKP_GEAR) {
                if (v.gear == -2) strcpy(vb, "R");
                else if (v.gear == 0) strcpy(vb, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(vb, sizeof vb, "%d", v.gear);
                else strcpy(vb, "-");
            } else {
                fmtVal(vb, sizeof vb, paramValue(v, p), paramDec(p));
            }
        }
        cv.text(font_small, x0 + 5, y0 + (is480() ? 86 : 68), loB, dimCol, ALIGN_LEFT);
        cv.text(font_small, x0 + cw - 5, y0 + (is480() ? 86 : 68), hiB, dimCol, ALIGN_RIGHT);
        cv.text(font_small, x0 + cw / 2, y0 + (is480() ? 60 : 48), paramUnit(p), dimCol, ALIGN_CENTER);
        cv.text(font_bold, x0 + cw / 2, y0 + (is480() ? 76 : 62), vb, ok ? txtCol : c(0x64748B), ALIGN_CENTER, 0, true);
        cv.text(font_small, x0 + cw / 2, y0 + ch - 7, paramName(p), c(0xE8EEF4), ALIGN_CENTER);
    }
}

void MockupUI::drawDriveGt7(Canvas &cv, const MkView &v, uint32_t nowMs, bool ice) {
    // E.D.I.T.H. GT-7 Hybrid Skin: 150 KB RGB565 pre-rendered bezel + live AA needle & cards_[1..4]
    const uint16_t *bg = ice ? kGt7IceBg : kGt7YellowBg;
    if (cv.y0 < 218 && !is480() && cv.px) {
        int dstX0 = -cv.x0;
        int dstX1 = 320 - cv.x0;
        if (dstX0 < cv.clipX0) dstX0 = cv.clipX0;
        if (dstX1 > cv.clipX1) dstX1 = cv.clipX1;
        if (dstX0 < 0) dstX0 = 0;
        if (dstX1 > cv.w) dstX1 = cv.w;
        int copyW = dstX1 - dstX0;
        if (copyW > 0) {
            int srcX0 = dstX0 + cv.x0;
            int rEnd = (cv.y0 + cv.h < 218) ? cv.h : (218 - cv.y0);
            for (int r = 0; r < rEnd; r++) {
                memcpy(cv.px + r * cv.w + dstX0, bg + (cv.y0 + r) * 320 + srcX0, (size_t)copyW * sizeof(uint16_t));
            }
        }
    } else if (cv.hit(0, 0, uiW(), is480() ? 290 : 218)) {
        cv.fillRect(0, 0, uiW(), is480() ? 290 : 218, c(0x040507));
    }

    const uint16_t valCol = ice ? c(0xDCF8FF) : c(0xFFD646);
    const uint16_t barHi  = ice ? c(0x30D0FF) : c(0xFFCC26);
    const uint16_t barMid = c(0xFF7628);
    const uint16_t barRed = c(0xFF2D37);
    const uint16_t lblCol = c(0xE8EEF6);
    const uint16_t dimCol = c(0x707E92);
    const uint16_t nCol   = ice ? c(0xFF3A48) : c(0xE81820);
    const uint16_t nHi    = c(0xFFB4AC);
    const bool shift = !v.stale && v.rpm >= shiftRpm_ && (((nowMs / 90) % 2) == 0);

    if (shift && cv.hit(0, 0, 320, 14)) {
        cv.fillRect(0, 0, 320, 14, c(0xD81822));
        cv.text(font_bold, 160, 11, "SHIFT!", 0xFFFF, ALIGN_CENTER);
    }

    // 4 swappable side cards: cards_[1..4]
    const int cardPos[4][3] = {
        { 2,   18,  0 }, // top-left
        { 2,   110, 0 }, // bot-left
        { 216, 18,  1 }, // top-right
        { 216, 110, 1 }  // bot-right
    };
    for (int i = 0; i < 4; i++) {
        const int cx = cardPos[i][0], cy = cardPos[i][1];
        const bool rightSide = (cardPos[i][2] == 1);
        if (!cv.hit(cx, cy, 102, 88)) continue;
        const int p = cards_[i + 1];
        const bool ok = !v.stale && (v.has[p] || p == MKP_SPEED || p == MKP_RPM);
        const float dispV = paramValue(v, p);
        const uint32_t pCol = ok ? paramColor(v, p, dispV) : 0x707E92;
        const uint16_t vCol = (pCol == T().bad) ? barRed : ((pCol == T().warn) ? barMid : (ok ? valCol : dimCol));

        // 9-segment outer vertical bar rail
        if (ok && kMeta[p].maxV > kMeta[p].minV) {
            float rawBar = ((fahr_ && isTempParam(p)) || (boostPsi_ && p == MKP_BOOST)) ? v.val[p] : dispV;
            float n = clampf((rawBar - kMeta[p].minV) / (kMeta[p].maxV - kMeta[p].minV), 0.0f, 1.0f);
            int lit = (int)lroundf(n * 9.0f);
            int sx = rightSide ? (cx + 102 - 4 - 8) : (cx + 4);
            for (int k = 0; k < lit; k++) {
                int sy = cy + 13 + (int)lroundf((8 - k) * 7.5f);
                uint16_t sc = (k >= 8) ? barRed : ((k >= 6) ? barMid : barHi);
                cv.fillRect(sx, sy, 8, 5, sc);
            }
        }

        char vb[12] = "--";
        if (ok) {
            if (p == MKP_GEAR) {
                if (v.gear == -2) strcpy(vb, "R");
                else if (v.gear == 0) strcpy(vb, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(vb, sizeof vb, "%d", v.gear);
                else strcpy(vb, "-");
            } else {
                fmtVal(vb, sizeof vb, dispV, paramDec(p));
            }
        }
        const int tx = rightSide ? (cx + 102 - 15) : (cx + 15);
        const TextAlign al = rightSide ? ALIGN_RIGHT : ALIGN_LEFT;
        const bool wide = (strlen(vb) >= 4);
        cv.text(font_small, tx, cy + 16, paramUnit(p), vCol, al);
        cv.text(wide ? font_num18 : font_num28, tx, cy + (wide ? 52 : 56), vb, vCol, al, 0, true);
        cv.text(font_label, tx, cy + 76, paramName(p), lblCol, al);
    }

    // Bottom-right smoked-glass pocket: GEAR | km/h | ECO
    if (cv.hit(158, 114, 76, 70)) {
        char gBuf[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) strcpy(gBuf, "R");
            else if (v.gear == 0) strcpy(gBuf, "N");
            else if (v.gear >= 1 && v.gear <= 7) snprintf(gBuf, sizeof gBuf, "%d", v.gear);
        }
        const bool isChr = (strcmp(gBuf, "N") == 0 || strcmp(gBuf, "R") == 0 || strcmp(gBuf, "-") == 0);
        cv.text(isChr ? font_bold : font_num28, 174, isChr ? 140 : 146, gBuf,
                shift ? barRed : (strcmp(gBuf, "R") == 0 ? barMid : 0xFFFF), ALIGN_CENTER);
        cv.text(font_small, 174, 158, "GEAR", dimCol, ALIGN_CENTER);

        char spB[8] = "--";
        if (!v.stale) snprintf(spB, sizeof spB, "%d", (int)lroundf(mph_ ? v.speed * 0.621371f : (float)v.speed));
        cv.text(font_num18, 211, 144, spB, 0xFFFF, ALIGN_CENTER, 0, true);
        cv.text(font_small, 211, 158, mph_ ? "mph" : "km/h", dimCol, ALIGN_CENTER);

        char ecoB[18] = "--.-";
        if (!v.stale && v.has[MKP_FUEL]) {
            if (v.fuelIsIdleLph) snprintf(ecoB, sizeof ecoB, "%.1f L/h", (double)v.val[MKP_FUEL]);
            else snprintf(ecoB, sizeof ecoB, "%.1f %s", (double)paramValue(v, MKP_FUEL), mph_ ? "mpg" : (econL100_ ? "L/100" : "km/L"));
        }
        cv.text(font_small, 196, 176, ecoB, lblCol, ALIGN_CENTER);
    }

    // Center AA Red Tapered RPM Needle (0..8000 RPM)
    const float cx = 160.0f, cy = 108.0f;
    if (cv.hit((int)cx - 80, (int)cy - 80, 160, 160)) {
        const float maxR = (rpmScale_ >= 8000) ? (float)rpmScale_ : 8000.0f;
        const float u = v.stale ? 0.0f : clampf((float)v.rpm / maxR, 0.0f, 1.0f);
        const float rad = (94.0f + u * 262.0f) * (3.14159265f / 180.0f);
        const float ca = cosf(rad), sa = sinf(rad), px = -sa, py = ca;
        const float tipX = cx + ca * 71.0f, tipY = cy + sa * 71.0f;
        const float tailX = cx - ca * 12.0f, tailY = cy - sa * 12.0f;
        const float wb = 3.1f, wt = 0.9f;

        cv.fillTriangle(tailX + px * wb + 2.0f, tailY + py * wb + 2.0f,
                        tailX - px * wb + 2.0f, tailY - py * wb + 2.0f,
                        tipX + 2.0f, tipY + 2.0f, c(0x0A0C10));
        cv.fillTriangle(tailX + px * wb, tailY + py * wb,
                        tailX - px * wb, tailY - py * wb,
                        tipX + px * wt, tipY + py * wt, shift ? barRed : nCol);
        cv.fillTriangle(tailX - px * wb, tailY - py * wb,
                        tipX - px * wt, tipY - py * wt,
                        tipX + px * wt, tipY + py * wt, shift ? barRed : nCol);
        cv.line(tailX, tailY, tipX, tipY, nHi);
        cv.fillCircle(cx, cy, 7.0f, c(0x780C10));
        cv.fillCircle(cx, cy, 5.2f, shift ? barRed : nCol);
        cv.fillCircle(cx - 1.2f, cy - 1.2f, 2.0f, nHi);
    }
}
#else
void MockupUI::drawDriveR34(Canvas &cv, const MkView &v, uint32_t nowMs) { drawDriveRing(cv, v, nowMs); }
void MockupUI::drawDriveMfdArc(Canvas &cv, const MkView &v, uint32_t nowMs) { drawDriveRing(cv, v, nowMs); }
void MockupUI::drawDriveGt7(Canvas &cv, const MkView &v, uint32_t nowMs, bool ice) { (void)ice; drawDriveRing(cv, v, nowMs); }
#endif

void MockupUI::drawDrivePixel(Canvas &cv, const MkView &v, uint32_t nowMs) {
    // MECHA PIXEL HUD (#5): Palette32+RLE armored visor + energy RPM bar + reticle + 4 angular swappable slots
    const MkTheme &th = T();
    const int W = 320;
    const int fy = 218;
    const int maxRpm = (rpmScale_ > 0) ? rpmScale_ : 7000;
    const float rpmFrac = (!v.stale) ? clampf((float)v.rpm / (float)maxRpm, 0.0f, 1.0f) : 0.0f;
    const bool isShift = (!v.stale && v.rpm >= shiftRpm_);
    const bool flash   = isShift && (((nowMs / 100) % 2) == 0);

    // 1. Pre-rendered 32-color armored mecha cockpit plate (23.0 KB RLE)
#if !defined(EDITH_OPEN_BUILD)
    blitRleSkin(cv, kMechaPal, kMechaRowOff, kMechaRle, fy);
#endif

    // 2. Fighter-style 26-segment dual-tone RPM energy bar across top visor
    if (cv.hit(20, 24, 280, 34)) {
        const int segs = 26;
        const int lit = (int)lroundf(rpmFrac * (float)segs);
        for (int i = 0; i < segs; i++) {
            int bx = 24 + (i * 272) / segs;
            uint16_t col = c(0x0C1C20);
            if (i < lit) {
                col = c((i >= 20) ? 0xFF2A3B : (i >= 15 ? 0xFFB000 : 0x2EE6A6));
            }
            cv.fillRect(bx, 26, 8, 12, col);
            if (i < lit) {
                cv.blendRect(bx, 26, 8, 3, 0xFFFF, 78);
            }
        }
        char rb[16];
        if (!v.stale) snprintf(rb, sizeof rb, "RPM %d", (v.rpm / 10) * 10);
        else strcpy(rb, "RPM ----");
        cv.text(font_small, 24, 52, rb, c(isShift ? 0xFF3850 : 0x2EE6A6));
        cv.text(font_small, 296, 52,
                (isShift && flash) ? "[REDLINE / SHIFT]" : "UNIT-01 ACTIVE",
                c(isShift ? 0xFF3850 : 0x00F0FF), ALIGN_RIGHT);
    }

    // 3. Tactical visor targeting reticle + huge center SPEED + side TPS/LOAD + GEAR box
    if (cv.hit(18, 60, 284, 96)) {
        uint16_t retCol = c((isShift && flash) ? 0xFF2A3B : 0x0D5566);
        cv.strokeRect(102, 64, 116, 78, retCol, 1);
        cv.fillRect(94, 103, 12, 1, retCol);
        cv.fillRect(214, 103, 12, 1, retCol);

        // Hero SPEED
        char sb[10];
        if (!v.stale) snprintf(sb, sizeof sb, "%d", mph_ ? (int)lroundf((float)v.speed * 0.621371f) : v.speed);
        else strcpy(sb, "---");
        cv.text(font_dash_speed, 161, 119, sb, c(0x084838), ALIGN_CENTER);
        cv.text(font_dash_speed, 160, 118, sb, c(0xF2FFF8), ALIGN_CENTER);
        cv.text(font_small, 160, 136, mph_ ? "MPH" : "KM / H", c(0x00F0FF), ALIGN_CENTER);

        // Left indicator stack: TPS & LOAD
        cv.text(font_small, 28, 84, "TPS", c(0x7AA49C));
        char tb[10];
        if (!v.stale && v.has[MKP_THR]) snprintf(tb, sizeof tb, "%d%%", (int)lroundf(v.val[MKP_THR]));
        else strcpy(tb, "--%");
        cv.text(font_bold, 28, 101, tb, c(0xFFB000));

        cv.text(font_small, 28, 122, "LOAD", c(0x7AA49C));
        char lb[10];
        if (!v.stale && v.has[MKP_LOAD]) snprintf(lb, sizeof lb, "%d%%", (int)lroundf(v.val[MKP_LOAD]));
        else strcpy(lb, "--%");
        cv.text(font_bold, 28, 139, lb, c(0x2EE6A6));

        // Right GEAR box
        cv.blendRect(244, 72, 48, 62, c(isShift ? 0xFF2A3B : 0x2EE6A6), 38);
        cv.strokeRect(244, 72, 48, 62, c((isShift && flash) ? 0xFF2A3B : 0x2EE6A6), 2);
        cv.text(font_small, 268, 84, "GEAR", c(0x80B8AA), ALIGN_CENTER);
        char gb[4] = "-";
        if (!v.stale) {
            if (v.gear == -2) strcpy(gb, "R");
            else if (v.gear == 0) strcpy(gb, "N");
            else if (v.gear > 0) snprintf(gb, sizeof gb, "%d", v.gear);
        }
        cv.text(font_num28, 268, 122, gb, c((isShift && flash) ? 0xFF2A3B : 0xFFB000), ALIGN_CENTER);
    }

    // 4. Bottom 4 angular swappable telemetry slots (cards_[1..4])
    static const int mx[4] = { 10, 86, 162, 238 };
    static const uint32_t mCol[4] = { 0x2EE6A6, 0x00F0FF, 0xFFB000, 0x2EE6A6 };
    if (cv.hit(0, 168, W, 46)) {
        for (int i = 0; i < 4; i++) {
            int bx = mx[i];
            int p = cards_[i + 1];
            bool ok = !v.stale && v.has[p];
            uint32_t z = ok ? paramColor(v, p, v.val[p]) : th.acc;
            uint16_t vc = c((z == th.bad) ? 0xFF2A3B : ((z == th.warn) ? 0xFFB000 : mCol[i]));
            cv.text(font_small, bx + 7, 185, paramName(p), c(0x78A49C));
            if (!ok) {
                cv.text(font_bold, bx + 36, 203, "--", c(0x526A68), ALIGN_CENTER);
            } else {
                char vb[14];
                fmtVal(vb, sizeof vb, paramValue(v, p), paramDec(p));
                cv.text(font_bold, bx + 36, 203, vb, vc, ALIGN_CENTER);
            }
        }
    }

    // 5. Redline visor perimeter strobe
    if (isShift && flash) {
        cv.strokeRect(14, 16, 292, 148, c(0xFF2A3B), 3);
    }
}

void MockupUI::drawDriveClassicV2(Canvas &cv, const MkView &v, uint32_t nowMs) {
    const MkTheme &th = T();
    const int W = uiW();
    const int dashH = is480() ? 288 : 218;
    const bool sh = !v.stale && v.rpm >= shiftRpm_;

    // Top RPM header (no shift-light bar — full height goes to the 6 equal cards)
    const int stripH = is480() ? 40 : 31;
    const int stripBaseY = is480() ? 31 : 25;
    if (cv.hit(0, 0, W, stripH + 2)) {
        cv.text(font_small, is480() ? 8 : 5, stripBaseY, v.stale ? "RPM ---" : "RPM", c(th.lab));
        if (!v.stale) {
            char rb[12]; snprintf(rb, sizeof rb, "%d", (v.rpm / 10) * 10);
            uint32_t z = paramColor(v, MKP_RPM, (float)v.rpm);
            uint32_t rpmCol = (z == th.acc) ? th.txt : z;
            drawValText(cv, font_rpm, is480() ? 48 : 35, stripBaseY, rb, th, rpmCol, ALIGN_LEFT, true);
        }
        drawGearInd(cv, v, nowMs, is480() ? 5 : 4);

        bool wOil = false;
        float wC = 0.0f;
        bool hasWarm = !v.stale && warmTempState(v, wOil, wC);
        bool coldWarm = warmGuard_ && hasWarm && wC < (float)warmTargetC_;
        bool coldRev  = coldWarm && coldRevRpm_ > 0 && wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_;
        const int rx = W - (is480() ? 8 : 5);
        if (sh) {
            if (((nowMs / 100) % 2) == 0) {
                cv.text(font_bold, rx, stripBaseY, "SHIFT", c(th.shiftFill ? th.shiftFill : th.bad), ALIGN_RIGHT);
            }
        } else if (coldRev) {
            if (((nowMs / 250) % 2) == 0) {
                char wb[14]; snprintf(wb, sizeof wb, "COLD <%.1fK", (double)(coldRevRpm_ / 1000.0f));
                cv.text(font_small, rx, stripBaseY, wb, c(0x38BDF8), ALIGN_RIGHT);
            }
        } else if (coldWarm) {
            char wb[14];
            snprintf(wb, sizeof wb, "%s %d%s", wOil ? "OIL" : "WARM",
                     (int)lroundf(fahr_ ? cToF(wC) : wC), fahr_ ? "F" : "C");
            cv.text(font_small, rx, stripBaseY, wb, c(0x38BDF8), ALIGN_RIGHT);
        } else {
            cv.text(font_small, rx, stripBaseY, "READY", c(th.lab), ALIGN_RIGHT);
        }
    }

    // 6 equal swappable cards (3x2 grid) filling the full remaining height
    if (is480()) {
        static const int colX[3] = { 4, 163, 322 };
        static const int rowY[2] = { 44, 165 };
        for (int idx = 0; idx < 6; idx++) {
            drawCard(cv, v, colX[idx % 3], rowY[idx / 3], 154, 117, idx, false);
        }
    } else {
        static const int colX[3] = { 3, 109, 215 };
        static const int rowY[2] = { 33, 126 };
        for (int idx = 0; idx < 6; idx++) {
            drawCard(cv, v, colX[idx % 3], rowY[idx / 3], 102, 89, idx, false);
        }
    }

    // Screen-edge flashing shift-light glow around the perimeter at rpm >= shiftRpm_
    if (sh) {
        uint32_t flCol = th.shiftFill ? th.shiftFill : th.bad;
        bool flashOn = ((nowMs / 85) % 2) == 0;
        if (flashOn) {
            const uint16_t solid = c(flCol);
            const int bw = is480() ? 5 : 4;
            const int gw = is480() ? 6 : 4;
            cv.fillRect(0, 0, W, bw, solid);
            cv.fillRect(0, dashH - bw, W, bw, solid);
            cv.fillRect(0, bw, bw, dashH - bw * 2, solid);
            cv.fillRect(W - bw, bw, bw, dashH - bw * 2, solid);
            cv.blendRect(bw, bw, W - bw * 2, gw, solid, 125);
            cv.blendRect(bw, dashH - bw - gw, W - bw * 2, gw, solid, 125);
            cv.blendRect(bw, bw + gw, gw, dashH - (bw + gw) * 2, solid, 125);
            cv.blendRect(W - bw - gw, bw + gw, gw, dashH - (bw + gw) * 2, solid, 125);
        } else {
            const uint16_t dim = blend565(95, c(flCol), c(th.bg));
            cv.fillRect(0, 0, W, 2, dim);
            cv.fillRect(0, dashH - 2, W, 2, dim);
            cv.fillRect(0, 2, 2, dashH - 4, dim);
            cv.fillRect(W - 2, 2, 2, dashH - 4, dim);
        }
    }
}

void MockupUI::drawDash(Canvas &cv, const MkView &v, uint32_t nowMs) {
    if (driveUi_ == 0) { drawDriveRing(cv, v, nowMs); return; }
    if (driveUi_ == 2) { drawDriveJdm80s(cv, v, nowMs); return; }
    if (driveUi_ == 3) { drawDriveApex(cv, v, nowMs); return; }
    if (driveUi_ == 4) { drawDriveR34(cv, v, nowMs); return; }
    if (driveUi_ == 5) { drawDrivePixel(cv, v, nowMs); return; }
    if (driveUi_ == 6) { drawDriveMfdArc(cv, v, nowMs); return; }
    if (driveUi_ == 7 || driveUi_ == 8) { drawDriveGt7(cv, v, nowMs, driveUi_ == 8); return; }
    if (driveUi_ == 9) { drawDriveClassicV2(cv, v, nowMs); return; }
    const MkTheme &th = T();
    const int W = uiW();
    drawRpmBar(cv, v);

    const int stripY = is480() ? 32 : 24;
    const int stripH = is480() ? 34 : 26;
    const int stripBaseY = is480() ? 58 : 46;
    if (cv.hit(0, stripY, W, stripH)) {
        cv.text(font_small, is480() ? 8 : 4, stripBaseY, v.stale ? "RPM ---" : "RPM", c(th.lab));
        if (!v.stale) {
            char rb[12]; snprintf(rb, sizeof rb, "%d", (v.rpm / 10) * 10);
            uint32_t z = paramColor(v, MKP_RPM, (float)v.rpm);
            drawValText(cv, font_rpm, is480() ? 48 : 34, stripBaseY, rb, th, z == th.acc ? th.txt : z, ALIGN_LEFT, true);
        }
        drawGearInd(cv, v, nowMs);
        bool sh = !v.stale && v.rpm >= shiftRpm_;
        bool wOil = false;
        float wC = 0.0f;
        bool hasWarm = !v.stale && warmTempState(v, wOil, wC);
        bool coldWarm = warmGuard_ && hasWarm && wC < (float)warmTargetC_;
        bool coldRev  = coldWarm && coldRevRpm_ > 0 && wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_;
        const int rx = W - (is480() ? 8 : 4);
        if (sh) {
            cv.text(font_small, rx, stripBaseY, "SHIFT", c(th.bad), ALIGN_RIGHT);
        } else if (coldRev) {
            if (((nowMs / 250) % 2) == 0) {
                char wb[14]; snprintf(wb, sizeof wb, "COLD <%.1fK", (double)(coldRevRpm_ / 1000.0f));
                cv.text(font_small, rx, stripBaseY, wb, c(0x38BDF8), ALIGN_RIGHT);
            }
        } else if (coldWarm) {
            char wb[14];
            snprintf(wb, sizeof wb, "%s %d%s", wOil ? "OIL" : "WARM",
                     (int)lroundf(fahr_ ? cToF(wC) : wC), fahr_ ? "F" : "C");
            cv.text(font_small, rx, stripBaseY, wb, c(0x38BDF8), ALIGN_RIGHT);
        } else {
            cv.text(font_small, rx, stripBaseY, "READY", c(th.lab), ALIGN_RIGHT);
        }
    }

    if (is480()) {
        drawCard(cv, v, 4,   68, 156, 180, 0, true);
        drawCard(cv, v, 166, 68, 152, 87,  1, false);
        drawCard(cv, v, 324, 68, 152, 87,  2, false);
        drawCard(cv, v, 166, 161,152, 87,  3, false);
        drawCard(cv, v, 324, 161,152, 87,  4, false);
    } else {
        drawCard(cv, v, 2,   50, 104, 132, 0, true);
        drawCard(cv, v, 110, 50, 103, 64,  1, false);
        drawCard(cv, v, 216, 50, 102, 64,  2, false);
        drawCard(cv, v, 110, 118,103, 64,  3, false);
        drawCard(cv, v, 216, 118,102, 64,  4, false);
    }

    const int py = is480() ? 254 : 188;
    const int ph = is480() ? 32 : 26;
    const int px0 = is480() ? 4 : 2;
    const int pw = W - px0 * 2;
    const int pty = is480() ? 275 : 205;
    if (cv.hit(px0, py, pw, ph)) {
        drawBox(cv, px0, py, pw, ph, th.panel, th.frameLine, th.lw);
        uint32_t rs = v.runMs / 1000;
        char b1[20], b2[16], b3[16];
        bool wOil = false;
        float wC = 0.0f;
        bool hasWarm = !v.stale && warmTempState(v, wOil, wC);
        if (v.stale) {
            strcpy(b1, "RUN --:--");
            strcpy(b2, "AMB: --");
            strcpy(b3, "BAT: --");
        } else {
            snprintf(b1, sizeof b1, "RUN %lu:%02lu", (unsigned long)(rs / 60), (unsigned long)(rs % 60));
            bool coldRev = warmGuard_ && hasWarm && coldRevRpm_ > 0 && wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_;
            if (coldRev) snprintf(b2, sizeof b2, "COLD! <%.1fK", (double)(coldRevRpm_ / 1000.0f));
            else if (v.has[MKP_AMB]) snprintf(b2, sizeof b2, "AMB:%d%s", (int)lroundf(fahr_ ? cToF(v.val[MKP_AMB]) : v.val[MKP_AMB]), fahr_ ? "F" : "C");
            else if (warmGuard_ && hasWarm && wC < (float)warmTargetC_) snprintf(b2, sizeof b2, wOil ? "WARM OIL" : "WARMING UP");
            else strcpy(b2, "AMB: --");
            snprintf(b3, sizeof b3, "BAT:%.1fV", (double)v.val[MKP_BATT]);
        }
        cv.text(font_small, is480() ? 14 : 10, pty, b1, c(v.stale ? th.lab : th.txt));
        bool coldCol = warmGuard_ && hasWarm && ((coldRevRpm_ > 0 && wC < (float)(warmTargetC_ - 5) && v.rpm >= coldRevRpm_) || (!v.has[MKP_AMB] && wC < (float)warmTargetC_));
        cv.text(font_small, is480() ? 248 : 168, pty, b2, c(coldCol ? 0x38BDF8 : th.lab), ALIGN_CENTER);
        uint32_t bc = v.stale ? th.lab : paramColor(v, MKP_BATT, v.val[MKP_BATT]);
        cv.text(font_small, W - (is480() ? 14 : 10), pty, b3, c(bc), ALIGN_RIGHT);
    }
}

void MockupUI::drawData(Canvas &cv, const MkView &v) {
    const MkTheme &th = T();
#if defined(EDITH_MOTO_BUILD)
    static const int kMotoItems[12] = {
        MKP_RPM, MKP_SPEED, MKP_COOL, MKP_IAT,
        MKP_MAP, MKP_THR,   MKP_BATT, MKP_AFR,
        MKP_TIMING, MKP_LOAD, MKP_FUEL, MKP_GEAR
    };
    for (int i = 0; i < 12; i++) {
        int x = 2 + (i % 4) * 79, y = 2 + (i / 4) * 54, w = 77, h = 52;
        if (!cv.hit(x, y, w, h)) continue;
        int p = kMotoItems[i];
        float val = paramValue(v, p);
        uint32_t col = paramColor(v, p, val);
        drawBox(cv, x, y, w, h, th.panel, th.line, th.lw);
        cv.text(font_small, x + 4, y + 12, paramName(p), c(th.lab));
        char vs[16] = "--";
        if (!v.stale && (v.has[p] || p == MKP_RPM || p == MKP_SPEED)) {
            if (p == MKP_GEAR) {
                if (v.gear == -2) strcpy(vs, "R");
                else if (v.gear == 0) strcpy(vs, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(vs, sizeof vs, "%d", v.gear);
                else strcpy(vs, "-");
            } else {
                fmtVal(vs, sizeof vs, val, paramDec(p));
            }
        }
        drawValText(cv, font_num18, x + w - 5, y + 41, vs, th, col, ALIGN_RIGHT, true);
    }
    // Bottom quick-action row (row 3)
    if (cv.hit(2, 164, 77, 52)) {
        drawBox(cv, 2, 164, 77, 52, th.panel, v.dtcCount ? th.warn : th.line, th.lw);
        cv.text(font_small, 6, 176, "DTC", c(th.lab));
        char db[8]; snprintf(db, sizeof db, "%d", v.dtcCount);
        cv.text(font_num18, 74, 205, db, c(v.dtcCount ? th.warn : th.segMid), ALIGN_RIGHT);
    }
    if (cv.hit(81, 164, 77, 52)) {
        drawBox(cv, 81, 164, 77, 52, th.panel, th.acc, 1);
        cv.text(font_small, 119, 180, "TUNING", c(th.lab), ALIGN_CENTER);
        cv.text(font_bold, 119, 202, "AFR MAP>", c(th.acc), ALIGN_CENTER);
    }
    if (cv.hit(160, 164, 77, 52)) {
        drawBox(cv, 160, 164, 77, 52, th.panel, th.line, 1);
        cv.text(font_small, 198, 180, "HONDA 4P", c(th.lab), ALIGN_CENTER);
        cv.text(font_bold, 198, 202, "10.4K", c(th.segMid), ALIGN_CENTER);
    }
    if (cv.hit(239, 164, 77, 52)) {
        drawBox(cv, 239, 164, 77, 52, th.panel, th.acc, 1);
        cv.text(font_small, 277, 180, "TIMER", c(th.lab), ALIGN_CENTER);
        cv.text(font_bold, 277, 202, "DRAG >", c(th.acc), ALIGN_CENTER);
    }
    return;
#endif
    if (dataPage_ == 0) {
        static const int kItems[15] = {
            MKP_RPM, MKP_SPEED, MKP_COOL, MKP_OIL,
            MKP_IAT, MKP_AMB, MKP_BATT, MKP_THR,
            MKP_LOAD, MKP_MAP, MKP_BOOST, MKP_MAF,
            MKP_TIMING, MKP_FUEL, MKP_AFR
        };
        for (int i = 0; i < 15; i++) {
            int x = 2 + (i % 4) * 79, y = 2 + (i / 4) * 54, w = 77, h = 52;
            if (!cv.hit(x, y, w, h)) continue;
            int p = kItems[i];
            float val = paramValue(v, p);
            uint32_t col = paramColor(v, p, val);
            drawBox(cv, x, y, w, h, th.panel, th.line, th.lw);
            cv.text(font_small, x + 4, y + 12, paramName(p), c(th.lab));
            char vs[16] = "--";
            if (!v.stale && (v.has[p] || p == MKP_RPM || p == MKP_SPEED)) {
                fmtVal(vs, sizeof vs, val, paramDec(p));
            }
            drawValText(cv, font_num18, x + w - 5, y + 41, vs, th, col, ALIGN_RIGHT, true);
        }
        if (cv.hit(239, 164, 77, 52)) {
            drawBox(cv, 239, 164, 77, 52, th.panel, th.acc, 1);
            cv.text(font_small, 277, 180, "HV / DPF", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 277, 202, "PAGE 2 >", c(th.acc), ALIGN_CENTER);
        }
    } else {
        static const int kItems2[8] = {
            MKP_HV_SOC, MKP_HV_KW, MKP_HV_DV, MKP_DPF_SOOT,
            MKP_DPF_P, MKP_DPF_TMP, MKP_CACT, MKP_ATF
        };
        for (int i = 0; i < 8; i++) {
            int x = 2 + (i % 4) * 79, y = 2 + (i / 4) * 54, w = 77, h = 52;
            if (!cv.hit(x, y, w, h)) continue;
            int p = kItems2[i];
            float val = paramValue(v, p);
            uint32_t col = paramColor(v, p, val);
            drawBox(cv, x, y, w, h, th.panel, th.line, th.lw);
            cv.text(font_small, x + 4, y + 12, paramName(p), c(th.lab));
            char vs[16] = "--";
            if (!v.stale && v.has[p]) {
                fmtVal(vs, sizeof vs, val, kMeta[p].dec);
            }
            drawValText(cv, font_num18, x + w - 5, y + 41, vs, th, col, ALIGN_RIGHT, true);
        }
        if (cv.hit(2, 110, 77, 52)) {
            drawBox(cv, 2, 110, 77, 52, th.panel, th.acc, 1);
#if defined(EDITH_MOTO_BUILD)
            cv.text(font_small, 40, 126, "TUNING", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 40, 148, "AFR MAP>", c(th.acc), ALIGN_CENTER);
#else
            cv.text(font_small, 40, 126, "HYBRID", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 40, 148, "HV BATT>", c(th.acc), ALIGN_CENTER);
#endif
        }
        if (cv.hit(81, 110, 77, 52)) {
            drawBox(cv, 81, 110, 77, 52, th.panel, th.acc, 1);
#if defined(EDITH_MOTO_BUILD)
            cv.text(font_small, 119, 126, "HONDA 4P", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 119, 148, "K-LINE", c(th.segMid), ALIGN_CENTER);
#else
            cv.text(font_small, 119, 126, "DIESEL", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 119, 148, "DPF MON>", c(th.acc), ALIGN_CENTER);
#endif
        }
        if (cv.hit(160, 110, 77, 52)) {
            drawBox(cv, 160, 110, 77, 52, th.panel, th.line, th.lw);
            cv.text(font_small, 164, 122, "DTC", c(th.lab));
            char db[8]; snprintf(db, sizeof db, "%d", v.dtcCount);
            cv.text(font_num18, 232, 151, db, c(v.dtcCount ? th.warn : th.segMid), ALIGN_RIGHT);
        }
        {
            static const int kExtra[2][3] = {
                { MKP_FUEL_LVL, 239, 110 },
                { MKP_RANGE,      2, 164 }
            };
            for (int e = 0; e < 2; e++) {
                int p = kExtra[e][0], ex = kExtra[e][1], ey = kExtra[e][2];
                if (!cv.hit(ex, ey, 77, 52)) continue;
                float ev = paramValue(v, p);
                uint32_t ec = paramColor(v, p, ev);
                drawBox(cv, ex, ey, 77, 52, th.panel, th.line, th.lw);
                cv.text(font_small, ex + 4, ey + 12, paramName(p), c(th.lab));
                char vs[16] = "--";
                if (!v.stale && v.has[p]) fmtVal(vs, sizeof vs, ev, kMeta[p].dec);
                drawValText(cv, font_num18, ex + 72, ey + 41, vs, th, ec, ALIGN_RIGHT, true);
            }
        }
        if (cv.hit(239, 164, 77, 52)) {
            drawBox(cv, 239, 164, 77, 52, th.panel, th.acc, 1);
            cv.text(font_small, 277, 180, "STD PID", c(th.lab), ALIGN_CENTER);
            cv.text(font_bold, 277, 202, "< PAGE 1", c(th.acc), ALIGN_CENTER);
        }
    }
}

void MockupUI::drawFocus(Canvas &cv, const MkView &v) {
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 214, th.panel, th.line, th.lw);
    int p = clampi(focus_, 0, MKP_COUNT - 1);
    float val = paramValue(v, p);
    uint32_t col = paramColor(v, p, val);
    if (cv.hit(0, 0, 320, 120)) {
        char hd[40]; snprintf(hd, sizeof hd, "%s  PID %s", paramName(p), paramPid(p));
        cv.text(font_small, 10, 18, hd, c(th.lab));
        cv.text(font_small, 310, 18, paramUnit(p), c(th.lab), ALIGN_RIGHT);
        cv.fillTriangle(10, 74, 20, 66, 20, 82, c(th.lab));
        cv.fillTriangle(310, 74, 300, 66, 300, 82, c(th.lab));
        char vs[16] = "--";
        if (!v.stale) {
            if (p == MKP_GEAR) {
                if (v.gear == -2) strcpy(vs, "R");
                else if (v.gear == 0) strcpy(vs, "N");
                else if (v.gear >= 1 && v.gear <= 7) snprintf(vs, sizeof vs, "%d", v.gear);
                else strcpy(vs, "-");
            } else {
                fmtVal(vs, sizeof vs, val, paramDec(p));
            }
        }
        const GaugeFont &ffn = (strcmp(vs, "N") == 0 || strcmp(vs, "R") == 0) ? font_bold : font_num40;
        drawValText(cv, ffn, 160, 96, vs, th, col, ALIGN_CENTER, true);
    }
    if (cv.hit(14, 114, 292, 16)) {
        cv.fillRect(14, 116, 292, 10, c(th.track));
        if (!v.stale) {
            float rawBarV = ((fahr_ && isTempParam(p)) || (boostPsi_ && p == MKP_BOOST)) ? v.val[p] : val;
            float n = clampf((rawBarV - kMeta[p].minV) / (kMeta[p].maxV - kMeta[p].minV), 0.0f, 1.0f);
            cv.fillRect(14, 116, (int)(292 * n), 10, c((col == th.bad || col == th.warn) ? col : th.acc));
        }
    }
    if (cv.hit(14, 130, 292, 70)) {
        char mn[12], mx[12];
        float mnV = (fahr_ && isTempParam(p)) ? cToF(kMeta[p].minV) : ((boostPsi_ && p == MKP_BOOST) ? kMeta[p].minV * 14.5038f : kMeta[p].minV);
        float mxV = (fahr_ && isTempParam(p)) ? cToF(kMeta[p].maxV) : ((boostPsi_ && p == MKP_BOOST) ? kMeta[p].maxV * 14.5038f : kMeta[p].maxV);
        fmtVal(mn, sizeof mn, mnV, paramDec(p));
        fmtVal(mx, sizeof mx, mxV, paramDec(p));
        cv.text(font_small, 14, 142, mn, c(th.lab));
        cv.text(font_small, 306, 142, mx, c(th.lab), ALIGN_RIGHT);
        cv.text(font_small, 160, 200, "TAP SIDES TO SWITCH  |  TAP BOTTOM TO EXIT", c(th.lab), ALIGN_CENTER);
    }
}

void MockupUI::drawGraph(Canvas &cv, const MkView &v) {
    (void)v;
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 182, th.panel, th.line, th.lw);
    if (cv.hit(0, 0, 320, 184)) {
        cv.text(font_bold, 10, 18, "RPM", c(th.acc));
        cv.text(font_bold, 54, 18, "SPD", c(th.segMid));
        cv.text(font_bold, 98, 18, "THR", c(th.warn));
        for (int g = 1; g < 4; g++) {
            int gy = 28 + g * 37;
            cv.fillRect(10, gy, 300, 1, c(th.track));
        }
        if (histLen_ > 1) {
            for (int i = 1; i < histLen_; i++) {
                float x0 = 10.0f + 300.0f * (i - 1) / (HIST_N - 1);
                float x1 = 10.0f + 300.0f * i / (HIST_N - 1);
                auto py = [&](float val, float maxV) {
                    return 176.0f - 148.0f * clampf(val / maxV, 0.0f, 1.0f);
                };
                cv.line(x0, py(hist_[i - 1].rpm, (float)rpmScale_), x1, py(hist_[i].rpm, (float)rpmScale_), c(th.acc));
                cv.line(x0, py(hist_[i - 1].spd, 200.0f),  x1, py(hist_[i].spd, 200.0f),  c(th.segMid));
                cv.line(x0, py(hist_[i - 1].thr, 100.0f),  x1, py(hist_[i].thr, 100.0f),  c(th.warn));
            }
        }
    }
    if (cv.hit(2, 188, 316, 26)) {
        drawBox(cv, 2, 188, 316, 26, th.panel, th.line, th.lw);
        char b[40]; snprintf(b, sizeof b, "PEAK RPM: %d   MAX SPD: %d", (int)peakRpm_, (int)maxSpeed_);
        cv.text(font_small, 160, 205, b, c(th.txt), ALIGN_CENTER);
    }
}

static uint32_t dragInterpCrossing(uint32_t prevMs, float prevSpd, uint32_t nowMs, float nowSpd, float targetSpd) {
    if (nowMs <= prevMs || (nowMs - prevMs) > 600 || nowSpd <= prevSpd) return nowMs;
    float frac = (targetSpd - prevSpd) / (nowSpd - prevSpd);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    return prevMs + (uint32_t)lroundf((float)(nowMs - prevMs) * frac);
}

static void fmtDragMs(char *out, size_t outSz, uint32_t ms) {
    if (ms > 99990) ms = 99990;
    snprintf(out, outSz, "%.2f", (double)ms / 1000.0);
}

void MockupUI::resetDrag() {
    dragState_ = DRAG_WAIT_STOP;
    dragStopSinceMs_ = 0;
    dragStartMs_ = 0;
    dragT60Ms_ = 0;
    dragT100Ms_ = 0;
    dragPeakSpd_ = 0.0f;
    dragAbortStopMs_ = 0;
    dragLastSpd_ = 0.0f;
    dragLastMs_ = 0;
}

void MockupUI::updateDrag(const MkView &v, uint32_t nowMs) {
    if (v.stale || !v.has[MKP_SPEED]) {
        if (dragState_ == DRAG_ARMED) {
            dragState_ = DRAG_WAIT_STOP;
            dragStopSinceMs_ = 0;
        } else if (dragState_ == DRAG_WAIT_STOP) {
            dragStopSinceMs_ = 0;
        }
        return;
    }

    float spd = mph_ ? (v.rawSpeedKmh * 0.621371f) : v.rawSpeedKmh;
    if (spd < 0.0f) spd = 0.0f;
    const float stopThresh   = mph_ ? 0.65f : 1.0f;
    const float launchThresh = mph_ ? 1.25f : 2.0f;
    const float tgt1         = mph_ ? 30.0f : 60.0f;
    const float tgt2         = mph_ ? 60.0f : 100.0f;

    switch (dragState_) {
        case DRAG_WAIT_STOP:
            if (spd <= stopThresh) {
                if (dragStopSinceMs_ == 0) dragStopSinceMs_ = nowMs;
                else if ((nowMs - dragStopSinceMs_) >= 400) {
                    dragState_ = DRAG_ARMED;
                    dragT60Ms_ = 0;
                    dragT100Ms_ = 0;
                    dragPeakSpd_ = spd;
                    dragAbortStopMs_ = 0;
                }
            } else {
                dragStopSinceMs_ = 0;
            }
            break;

        case DRAG_ARMED:
            if (spd >= launchThresh) {
                uint32_t startMs = nowMs;
                if (dragLastMs_ > 0 && nowMs > dragLastMs_ && (nowMs - dragLastMs_) <= 500 && dragLastSpd_ < spd) {
                    startMs = dragInterpCrossing(dragLastMs_, dragLastSpd_, nowMs, spd, stopThresh);
                }
                dragState_ = DRAG_RUNNING;
                dragStartMs_ = startMs;
                dragT60Ms_ = 0;
                dragT100Ms_ = 0;
                dragPeakSpd_ = spd;
                dragAbortStopMs_ = 0;
            }
            break;

        case DRAG_RUNNING:
        case DRAG_DONE:
            break;
    }

    if (dragState_ == DRAG_RUNNING) {
        if (spd > dragPeakSpd_) dragPeakSpd_ = spd;
        if (dragT60Ms_ == 0 && spd >= tgt1) {
            uint32_t t60 = (dragLastMs_ > 0) ? dragInterpCrossing(dragLastMs_, dragLastSpd_, nowMs, spd, tgt1) : nowMs;
            dragT60Ms_ = (t60 > dragStartMs_) ? (t60 - dragStartMs_) : 1;
        }
        if (dragT100Ms_ == 0 && spd >= tgt2) {
            uint32_t t100 = (dragLastMs_ > 0) ? dragInterpCrossing(dragLastMs_, dragLastSpd_, nowMs, spd, tgt2) : nowMs;
            dragT100Ms_ = (t100 > dragStartMs_) ? (t100 - dragStartMs_) : 1;
            dragState_ = DRAG_DONE;
            if (!mph_) {
                if (dragBest100Ms_ == 0 || dragT100Ms_ < dragBest100Ms_) {
                    dragBest100Ms_ = dragT100Ms_;
                    if (!simMode_) {
                        savedBest100Ms_ = dragBest100Ms_;
                        Preferences p;
                        if (p.begin("mkui", false)) { p.putUInt("best100", savedBest100Ms_); p.end(); }
                        toast("NEW PERSONAL BEST!", nowMs);
                    } else {
                        toast("SIM RUN COMPLETE", nowMs);
                    }
                } else {
                    toast("RUN COMPLETE!", nowMs);
                }
            } else {
                if (dragBest100Ms_ == 0 || dragT100Ms_ < dragBest100Ms_) dragBest100Ms_ = dragT100Ms_;
                toast("RUN COMPLETE!", nowMs);
            }
        } else if (spd <= stopThresh) {
            if (dragAbortStopMs_ == 0) dragAbortStopMs_ = nowMs;
            else if ((nowMs - dragAbortStopMs_) >= 1500) {
                resetDrag();
                dragStopSinceMs_ = nowMs;
            }
        } else {
            dragAbortStopMs_ = 0;
        }
    }

    if (dragState_ == DRAG_RUNNING) {
        if (dragLastMs_ == 0 || fabsf(spd - dragLastSpd_) >= 0.05f) {
            dragLastSpd_ = spd;
            dragLastMs_ = nowMs;
        }
    } else {
        dragLastSpd_ = spd;
        dragLastMs_ = nowMs;
    }
}

void MockupUI::drawDrag(Canvas &cv, const MkView &v, uint32_t nowMs) {
    const MkTheme &th = T();
    bool blink = ((nowMs / 350) % 2) == 0;

    // 1. Top status banner
    uint32_t stCol = th.lab;
    uint32_t stBorder = th.line;
    const char *stStr = "STOP TO ARM";
    if (v.stale) {
        stStr = "NO OBD LINK";
        stCol = th.bad;
        stBorder = th.bad;
    } else if (!v.has[MKP_SPEED]) {
        stStr = "NO SPEED PID";
        stCol = th.warn;
        stBorder = th.warn;
    } else {
        switch (dragState_) {
            case DRAG_WAIT_STOP: stStr = "STOP TO ARM"; stCol = th.lab; stBorder = th.line; break;
            case DRAG_ARMED:     stStr = blink ? "ARMED - GO!" : "READY..."; stCol = th.segMid; stBorder = th.segMid; break;
            case DRAG_RUNNING:   stStr = "TIMING..."; stCol = th.warn; stBorder = th.warn; break;
            case DRAG_DONE:      stStr = "COMPLETE"; stCol = th.acc; stBorder = th.acc; break;
        }
    }
    drawBox(cv, 2, 2, 316, 25, th.panel, stBorder, th.lw);
    if (cv.hit(2, 2, 316, 25)) {
        cv.text(font_bold, 10, 19, "DRAG TIMER", c(th.acc));
        cv.text(font_bold, 310, 19, stStr, c(stCol), ALIGN_RIGHT);
    }

    // 2. Hero Elapsed Timer + Live Speed card
    uint32_t heroBorder = (dragState_ == DRAG_RUNNING) ? th.warn : ((dragState_ == DRAG_ARMED) ? th.segMid : ((dragState_ == DRAG_DONE) ? th.acc : th.line));
    drawBox(cv, 2, 31, 316, 80, th.panel, heroBorder, th.lw);
    if (cv.hit(2, 31, 316, 80)) {
        cv.fillRect(214, 38, 1, 66, c(th.track));

        const char *runLbl = mph_ ? "0 - 60 MPH RUN" : "0 - 100 KM/H RUN";
        cv.text(font_small, 12, 45, runLbl, c(th.lab));
        if (simMode_) cv.text(font_small, 206, 45, "[SIM]", c(th.warn), ALIGN_RIGHT);

        char tbuf[16];
        uint32_t tCol = th.txt;
        if (dragState_ == DRAG_RUNNING) {
            fmtDragMs(tbuf, sizeof tbuf, nowMs - dragStartMs_);
            tCol = th.warn;
        } else if (dragState_ == DRAG_DONE) {
            fmtDragMs(tbuf, sizeof tbuf, dragT100Ms_);
            tCol = th.acc;
        } else {
            strlcpy(tbuf, "0.00", sizeof tbuf);
            tCol = (dragState_ == DRAG_ARMED) ? th.segMid : th.dimV;
        }
        draw7SegStr(cv, tbuf, 92, 94, 38, c(tCol), ALIGN_CENTER, th.glow && dragState_ >= DRAG_ARMED);
        cv.text(font_bold, 162, 94, "SEC", c(th.lab));

        cv.text(font_small, 266, 45, mph_ ? "MPH" : "KM/H", c(th.lab), ALIGN_CENTER);
        float liveSpd = v.has[MKP_SPEED] ? (mph_ ? (v.rawSpeedKmh * 0.621371f) : v.rawSpeedKmh) : 0.0f;
        if (liveSpd < 0.0f) liveSpd = 0.0f;
        char sb[12], pb[16];
        if (v.has[MKP_SPEED] && !v.stale) snprintf(sb, sizeof sb, "%d", (int)lroundf(liveSpd));
        else strlcpy(sb, "---", sizeof sb);
        draw7SegStr(cv, sb, 266, 85, 28, c(th.txt), ALIGN_CENTER, th.glow);
        snprintf(pb, sizeof pb, "PEAK %d", (int)lroundf(dragPeakSpd_));
        cv.text(font_small, 266, 104, pb, c(th.lab), ALIGN_CENTER);
    }

    // 3. Split & Personal Best cards
    struct SplitCard { int x, w; const char *lbl; uint32_t ms; uint32_t col; };
    const SplitCard sc[3] = {
        {   2, 102, mph_ ? "0-30 MPH"   : "0-60 KM/H",  dragT60Ms_,     th.txt },
        { 108, 104, mph_ ? "0-60 MPH"   : "0-100 KM/H", dragT100Ms_,    th.segMid },
        { 216, 102, mph_ ? "BEST (RAM)" : "BEST 0-100", dragBest100Ms_, th.acc }
    };
    for (int i = 0; i < 3; i++) {
        drawBox(cv, sc[i].x, 115, sc[i].w, 57, th.panel, th.line, th.lw);
        if (!cv.hit(sc[i].x, 115, sc[i].w, 57)) continue;
        cv.text(font_small, sc[i].x + sc[i].w / 2, 131, sc[i].lbl, c(th.lab), ALIGN_CENTER);
        char vb[16];
        if (sc[i].ms > 0) fmtDragMs(vb, sizeof vb, sc[i].ms);
        else strlcpy(vb, "--.--", sizeof vb);
        draw7SegStr(cv, vb, sc[i].x + sc[i].w / 2, 163, 20, c(sc[i].ms > 0 ? sc[i].col : th.dimV), ALIGN_CENTER, th.glow && sc[i].ms > 0);
    }

    // 4. Bottom Action Buttons
    drawBox(cv, 2, 176, 154, 36, th.panel, th.acc, 1);
    if (cv.hit(2, 176, 154, 36)) {
        cv.text(font_bold, 79, 199, "RE-ARM / RESET", c(th.acc), ALIGN_CENTER);
    }
    bool clrConf = (dragClearTapMs_ != 0 && (nowMs - dragClearTapMs_) < 3000);
    drawBox(cv, 164, 176, 154, 36, clrConf ? th.bad : th.panel, th.bad, 1);
    if (cv.hit(164, 176, 154, 36)) {
        cv.text(font_bold, 241, 199, clrConf ? "CONFIRM?" : "CLEAR BEST", c(clrConf ? 0xffffff : th.bad), ALIGN_CENTER);
    }
}

void MockupUI::drawDiag(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    bool mil = (v.dtcCount > 0 || dtcListCount_ > 0);
#if defined(EDITH_MOTO_BUILD)
    // Ultra-simple glove-friendly Motorcycle DTC Reader / Clearer
    drawBox(cv, 2, 4, 316, 36, th.panel, mil ? th.warn : th.segMid, th.lw);
    if (cv.hit(2, 4, 316, 36)) {
        char st[36];
        if (mil) snprintf(st, sizeof st, "MIL ON - %d FAULT(S)", dtcListCount_ ? dtcListCount_ : v.dtcCount);
        else strcpy(st, "ECU OK - NO FAULT");
        cv.text(font_bold, 160, 27, st, c(mil ? th.warn : th.segMid), ALIGN_CENTER);
    }

    drawBox(cv, 2, 46, 316, 114, th.panel, mil ? th.warn : th.line, th.lw);
    if (cv.hit(2, 46, 316, 114)) {
        if (dtcListCount_ == 0) {
            cv.text(font_bold, 160, 96, "NO FAULT CODES", c(th.txt), ALIGN_CENTER);
            cv.text(font_small, 160, 118, "TAP  SCAN DTC  TO READ ECU", c(th.lab), ALIGN_CENTER);
        } else {
            for (int i = 0; i < dtcListCount_ && i < 4; i++) {
                int colX = (i % 2 == 0) ? 84 : 236;
                int rowY = 82 + (i / 2) * 44;
                cv.text(font_num28, colX, rowY, dtcCodes_[i], c(th.warn), ALIGN_CENTER);
            }
        }
    }

    {
        bool flashActive = ((int32_t)(pressUntilMs_ - nowMs) > 0);
        bool flashScan = flashActive && pressX_ == 2 && pressY_ == 168;
        drawBox(cv, 2, 168, 154, 46, flashScan ? th.acc : th.panel, th.acc, flashScan ? 2 : 1);
        if (cv.hit(2, 168, 154, 46)) {
            cv.text(font_bold, 79, 196, "SCAN DTC", c(flashScan ? th.onAcc : th.acc), ALIGN_CENTER);
        }

        bool flashClr = flashActive && pressX_ == 164 && pressY_ == 168;
        bool proOk = edithIsProUnlocked();
        drawBox(cv, 164, 168, 154, 46, flashClr ? th.acc : (dtcConfirm_ ? th.bad : th.panel), proOk ? th.bad : th.warn, flashClr ? 2 : 1);
        if (cv.hit(164, 168, 154, 46)) {
            if (!proOk) cv.text(font_bold, 241, 196, "CLR: PRO", c(flashClr ? th.onAcc : th.warn), ALIGN_CENTER);
            else cv.text(font_bold, 241, 196, dtcConfirm_ ? "CONFIRM?" : "CLEAR DTC", c(flashClr ? th.onAcc : (dtcConfirm_ ? 0xffffff : th.bad)), ALIGN_CENTER);
        }
    }
    return;
#endif
    drawBox(cv, 2, 2, 316, 30, th.panel, mil ? th.warn : th.line, th.lw);
    if (cv.hit(2, 2, 316, 30)) {
        char st[32];
        if (mil) snprintf(st, sizeof st, "MIL ON - %d CODE(S)", dtcListCount_ ? dtcListCount_ : v.dtcCount);
        else strcpy(st, "ECU OK - NO FAULT");
        cv.text(font_bold, 10, 21, st, c(mil ? th.warn : th.segMid));

        uint8_t sc = ai_.healthScore();
        uint32_t scCol = (sc >= 80) ? th.segMid : (sc >= 50 ? th.warn : th.bad);
        char ab[16]; snprintf(ab, sizeof ab, "AI:%u%%", (unsigned)sc);
        cv.text(font_bold, 310, 21, ab, c(scCol), ALIGN_RIGHT);
    }

    // AI Vehicle Health & Anomaly Card
    AiLevel lvl = ai_.level();
    uint32_t aiBorder = (lvl == AI_CRITICAL) ? th.bad : ((lvl == AI_ADVISORY) ? th.warn : th.line);
    drawBox(cv, 2, 36, 316, 66, th.panel, aiBorder, th.lw);
    if (cv.hit(2, 36, 316, 66)) {
        const char *stStr = (lvl == AI_CRITICAL) ? "CRITICAL" : ((lvl == AI_ADVISORY) ? "ADVISORY" : "OK");
        uint32_t stCol = (lvl == AI_CRITICAL) ? th.bad : ((lvl == AI_ADVISORY) ? th.warn : th.segMid);
        cv.text(font_bold, 10, 52, aiAlert_ ? "AI HEALTH" : "AI HEALTH (OFF)", c(th.acc));
        cv.text(font_bold, 310, 52, stStr, c(stCol), ALIGN_RIGHT);

        char hb[28], vb[28];
        snprintf(hb, sizeof hb, "HEAT:%+.1fC/10s", (double)ai_.heatRatePer10s());
        uint32_t vbCol = th.lab;
        if (ai_.lastCrankVolt() > 5.0f) {
            CrankGrade cg = ai_.crankGrade();
            const char *tag = (cg == CRANK_GOOD) ? "OK" : ((cg == CRANK_WEAK) ? "WK" : "BAD");
            vbCol = (cg == CRANK_GOOD) ? th.segMid : ((cg == CRANK_WEAK) ? th.warn : th.bad);
            snprintf(vb, sizeof vb, "CRANK:%.1fV %s", (double)ai_.lastCrankVolt(), tag);
        } else if (ai_.minVoltSeen() < 50.0f) {
            snprintf(vb, sizeof vb, "MIN BAT:%.1fV", (double)ai_.minVoltSeen());
        } else {
            strcpy(vb, "MIN BAT:--");
        }
        cv.text(font_small, 10, 71, hb, c(th.lab));
        cv.text(font_small, 310, 71, vb, c(vbCol), ALIGN_RIGHT);

        uint32_t msgCol = (lvl == AI_CRITICAL) ? th.bad : ((lvl == AI_ADVISORY) ? th.warn : th.txt);
        cv.text(font_bold, 10, 92, ai_.message(), c(msgCol));
        char eb[24];
        snprintf(eb, sizeof eb, "ECO:%u%%  TRIP>", (unsigned)ai_.ecoScore());
        cv.text(font_small, 310, 92, eb, c(th.acc), ALIGN_RIGHT);
    }

    // DTC Card
    drawBox(cv, 2, 106, 316, 68, th.panel, th.line, th.lw);
    if (cv.hit(2, 106, 316, 68)) {
        if (dtcListCount_ == 0) {
            cv.text(font_small, 12, 144, "TAP SCAN TO READ", c(th.lab));
        } else {
            for (int i = 0; i < dtcListCount_ && i < 3; i++) {
                cv.text(font_bold, 14, 125 + i * 20, dtcCodes_[i], c(th.warn));
            }
        }
        drawBox(cv, 194, 112, 118, 24, autoClrP0420_ ? th.acc : th.bg, autoClrP0420_ ? th.acc : th.line, 1);
        if (!edithIsProUnlocked()) {
            cv.text(font_small, 253, 128, "P0420: PRO", c(th.warn), ALIGN_CENTER);
        } else {
            cv.text(font_small, 253, 128, autoClrP0420_ ? "AUTO P0420:ON" : "AUTO P0420:OFF",
                    c(autoClrP0420_ ? th.onAcc : th.lab), ALIGN_CENTER);
        }
        bool flashActive = ((int32_t)(pressUntilMs_ - nowMs) > 0);
        bool flashDpf = flashActive && pressX_ == 194 && pressY_ == 142;
        drawBox(cv, 194, 142, 118, 24, flashDpf ? th.acc : th.bg, th.acc, flashDpf ? 2 : 1);
#if defined(EDITH_MOTO_BUILD)
        cv.text(font_small, 253, 158, "AFR MAP", c(flashDpf ? th.onAcc : th.acc), ALIGN_CENTER);
#else
        cv.text(font_small, 253, 158, "DPF MONITOR", c(flashDpf ? th.onAcc : th.acc), ALIGN_CENTER);
#endif
        if (p0420AutoCleared_) {
            cv.text(font_small, 12, 166, "AI CLEARED P0420", c(th.segMid));
        } else if (autoClrP0420_) {
            cv.text(font_small, 12, 166, "P0420 @ STOP ONLY", c(th.lab));
        }
    }

    SvcStatus svcSt = svc_.worstStatus();
    uint32_t svcCol = (svcSt == SVC_DUE) ? th.bad : ((svcSt == SVC_SOON) ? th.warn : th.acc);
    const char *svcLbl = (svcSt == SVC_DUE) ? "SVC DUE!" : ((svcSt == SVC_SOON) ? "SVC SOON" : "SERVICE");

    bool flashActive = ((int32_t)(pressUntilMs_ - nowMs) > 0);
    bool flashScan = flashActive && pressX_ == 2 && pressY_ == 178;
    drawBox(cv, 2, 178, 76, 34, flashScan ? th.acc : th.panel, th.acc, flashScan ? 2 : 1);
    if (cv.hit(2, 178, 76, 34)) cv.text(font_bold, 40, 199, "SCAN", c(flashScan ? th.onAcc : th.acc), ALIGN_CENTER);

    bool flashClr = flashActive && pressX_ == 82 && pressY_ == 178;
    drawBox(cv, 82, 178, 76, 34, flashClr ? th.acc : (dtcConfirm_ ? th.bad : th.panel), dtcConfirm_ ? th.bad : th.line, flashClr ? 2 : 1);
    if (cv.hit(82, 178, 76, 34)) {
        if (!edithIsProUnlocked()) {
            cv.text(font_bold, 120, 199, "CLR:PRO", c(flashClr ? th.onAcc : th.warn), ALIGN_CENTER);
        } else {
            cv.text(font_bold, 120, 199, dtcConfirm_ ? "CONFIRM?" : "CLEAR", c(flashClr ? th.onAcc : (dtcConfirm_ ? 0xffffff : th.bad)), ALIGN_CENTER);
        }
    }

    bool flashHv = flashActive && pressX_ == 162 && pressY_ == 178;
    drawBox(cv, 162, 178, 76, 34, flashHv ? th.acc : th.panel, th.acc, flashHv ? 2 : 1);
#if defined(EDITH_MOTO_BUILD)
    if (cv.hit(162, 178, 76, 34)) cv.text(font_bold, 200, 199, "AFR MAP", c(flashHv ? th.onAcc : th.acc), ALIGN_CENTER);
#else
    if (cv.hit(162, 178, 76, 34)) cv.text(font_bold, 200, 199, "HV BATT", c(flashHv ? th.onAcc : th.acc), ALIGN_CENTER);
#endif

    bool flashSvc = flashActive && pressX_ == 242 && pressY_ == 178;
    drawBox(cv, 242, 178, 76, 34, flashSvc ? th.acc : ((svcSt == SVC_DUE) ? th.bad : th.panel), svcCol, flashSvc ? 2 : 1);
    if (cv.hit(242, 178, 76, 34)) {
        cv.text(font_bold, 280, 199, svcLbl, c(flashSvc ? th.onAcc : ((svcSt == SVC_DUE) ? 0xffffff : svcCol)), ALIGN_CENTER);
    }
}

void MockupUI::drawHvBattery(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    const HvBatteryState &hv = v.hv;
    static const char *const kProfShort[HV_PROF_COUNT] = { "AUTO", "TOY G3/4", "TOY TNGA", "PRIUS G2", "HYU/KIA", "STD OBD" };
    const char *reqLbl = kProfShort[hvProfile_ % HV_PROF_COUNT];
    const char *actLbl = (hv.activeProf > 0 && hv.activeProf < HV_PROF_COUNT) ? kProfShort[hv.activeProf] : "PROBING";

    // Header bar
    drawBox(cv, 2, 2, 316, 26, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 26)) {
        char hdr[32];
        snprintf(hdr, sizeof hdr, "HV BATT (%s)", actLbl);
        cv.text(font_bold, 8, 19, hdr, c(th.acc));
        drawBox(cv, 196, 4, 74, 22, th.bg, th.acc, 1);
        cv.text(font_small, 233, 19, reqLbl, c(th.txt), ALIGN_CENTER);
        drawBox(cv, 274, 4, 42, 22, th.bg, th.line, 1);
        cv.text(font_small, 295, 19, "BACK", c(th.lab), ALIGN_CENTER);
    }

    // Top 3 KPI cards
    char b1[20], b2[20];
    drawBox(cv, 2, 32, 102, 56, th.panel, th.line, th.lw);
    if (cv.hit(2, 32, 102, 56)) {
        cv.text(font_small, 8, 46, "HV SOC", c(th.lab));
        if (hv.hasSoc) snprintf(b1, sizeof b1, "%.0f%%", (double)hv.soc);
        else strcpy(b1, "--");
        uint32_t socCol = (!hv.hasSoc) ? th.lab : (hv.soc >= 50.0f ? th.segMid : (hv.soc >= 35.0f ? th.warn : th.bad));
        cv.text(font_num18, 53, 72, b1, c(socCol), ALIGN_CENTER);
        cv.fillRect(8, 78, 90, 5, c(th.track));
        if (hv.hasSoc) {
            int bw = clampi((int)(90.0f * clampf(hv.soc / 100.0f, 0.0f, 1.0f)), 2, 90);
            cv.fillRect(8, 78, bw, 5, c(socCol));
        }
    }

    drawBox(cv, 109, 32, 102, 56, th.panel, th.line, th.lw);
    if (cv.hit(109, 32, 102, 56)) {
        cv.text(font_small, 115, 46, "PACK V / KW", c(th.lab));
        if (hv.hasPack) snprintf(b1, sizeof b1, "%.0fV", (double)hv.packV);
        else strcpy(b1, "--");
        cv.text(font_num18, 160, 69, b1, c(th.txt), ALIGN_CENTER);
        if (hv.hasPack) snprintf(b2, sizeof b2, "%+.1fkW %+.0fA", (double)hv.packKw, (double)hv.packA);
        else strcpy(b2, "WAIT ECU");
        uint32_t kwCol = (!hv.hasPack) ? th.lab : (hv.packKw < -0.5f ? th.segMid : (hv.packKw > 8.0f ? th.warn : th.acc));
        cv.text(font_small, 160, 83, b2, c(kwCol), ALIGN_CENTER);
    }

    drawBox(cv, 216, 32, 102, 56, th.panel, th.line, th.lw);
    if (cv.hit(216, 32, 102, 56)) {
        cv.text(font_small, 222, 46, "DELTA-V / TMP", c(th.lab));
        if (hv.hasBlocks) snprintf(b1, sizeof b1, "%.2fV", (double)hv.deltaV);
        else strcpy(b1, "--");
        uint32_t dvCol = (!hv.hasBlocks) ? th.lab : (hv.deltaV < 0.30f ? th.segMid : (hv.deltaV < 0.50f ? th.warn : th.bad));
        cv.text(font_num18, 267, 69, b1, c(dvCol), ALIGN_CENTER);
        const char *tu = fahr_ ? "F" : "C";
        float hvT = fahr_ ? cToF(hv.tempMax) : hv.tempMax;
        if (hv.hasTemp && hv.fanLvl >= 0) snprintf(b2, sizeof b2, "%.0f%s  FAN:%d", (double)hvT, tu, (int)hv.fanLvl);
        else if (hv.hasTemp) snprintf(b2, sizeof b2, "MAX %.0f%s", (double)hvT, tu);
        else strcpy(b2, "TEMP --");
        uint32_t tCol = (!hv.hasTemp) ? th.lab : (hv.tempMax >= 45.0f ? th.bad : (hv.tempMax >= 38.0f ? th.warn : th.txt));
        cv.text(font_small, 267, 83, b2, c(tCol), ALIGN_CENTER);
    }

    // Bottom main visualization card
    drawBox(cv, 2, 92, 316, 120, th.panel, th.line, th.lw);
    if (cv.hit(2, 92, 316, 120)) {
        if (hv.blockCount >= 6) {
            char subHdr[48];
            snprintf(subHdr, sizeof subHdr, "MIN B%u:%.2fV   MAX B%u:%.2fV",
                     (unsigned)hv.minIdx, (double)hv.minV, (unsigned)hv.maxIdx, (double)hv.maxV);
            cv.text(font_small, 10, 106, subHdr, c(th.txt));
            if (v.has[MKP_BATT]) {
                snprintf(b1, sizeof b1, "12V:%.1fV", (double)v.val[MKP_BATT]);
                cv.text(font_small, 310, 106, b1, c(th.lab), ALIGN_RIGHT);
            }
            const int n = hv.blockCount > 14 ? 14 : hv.blockCount;
            const int chartX = 10, chartY = 114, chartW = 298, chartH = 74;
            const int slotW = chartW / n;
            const int barW = slotW > 6 ? slotW - 4 : slotW - 2;
            float baseV = hv.minV - 0.30f;
            float spanV = (hv.maxV - baseV) + 0.25f;
            if (spanV < 0.8f) spanV = 0.8f;
            for (int i = 0; i < n; i++) {
                float pct = clampf((hv.blockV[i] - baseV) / spanV, 0.08f, 1.0f);
                int bh = (int)(pct * chartH);
                int bx = chartX + i * slotW + (slotW - barW) / 2;
                int by = chartY + chartH - bh;
                uint32_t col = th.acc;
                if (i + 1 == hv.minIdx) col = (hv.deltaV >= 0.30f) ? th.bad : th.warn;
                else if (i + 1 == hv.maxIdx) col = th.segMid;
                cv.fillRect(bx, chartY, barW, chartH, c(th.track));
                cv.fillRect(bx, by, barW, bh, c(col));
                char num[4]; snprintf(num, sizeof num, "%d", i + 1);
                cv.text(font_small, bx + barW / 2, 202, num, c(th.lab), ALIGN_CENTER);
            }
        } else if (hv.hasBlocks) {
            cv.text(font_bold, 10, 114, "MIN / MAX CELL TELEMETRY", c(th.acc));
            snprintf(b1, sizeof b1, "MIN CELL #%u: %.2fV", (unsigned)hv.minIdx, (double)hv.minV);
            cv.text(font_bold, 12, 144, b1, c(hv.deltaV >= 0.30f ? th.warn : th.txt));
            snprintf(b1, sizeof b1, "MAX CELL #%u: %.2fV", (unsigned)hv.maxIdx, (double)hv.maxV);
            cv.text(font_bold, 12, 170, b1, c(th.segMid));
            if (hv.hasTemp) {
                snprintf(b2, sizeof b2, "PACK TEMP: %.1f%s", (double)(fahr_ ? cToF(hv.tempMax) : hv.tempMax), fahr_ ? "F" : "C");
                cv.text(font_small, 12, 196, b2, c(th.lab));
            }
        } else if (hv.hasSoc || hv.hasPack) {
            cv.text(font_bold, 10, 114, "UNIVERSAL HYBRID / EV LIVE", c(th.acc));
            snprintf(b1, sizeof b1, "HV SOC: %s   PACK: %s",
                     hv.hasSoc ? "OK" : "--", hv.hasPack ? "OK" : "--");
            cv.text(font_small, 12, 144, b1, c(th.txt));
            if (v.has[MKP_BATT]) {
                float cltDisp = v.has[MKP_COOL] ? (fahr_ ? cToF(v.val[MKP_COOL]) : v.val[MKP_COOL]) : 0.0f;
                snprintf(b2, sizeof b2, "12V AUX: %.2fV   COOLANT: %.0f%s",
                         (double)v.val[MKP_BATT], (double)cltDisp, fahr_ ? "F" : "C");
                cv.text(font_small, 12, 170, b2, c(th.lab));
            }
        } else {
            cv.text(font_bold, 160, 136, v.stale ? "WAIT FOR OBD / ENABLE SIM" : "PROBING HYBRID ECU...", c(th.txt), ALIGN_CENTER);
            cv.text(font_small, 160, 162, "AUTO: PRIUS G3 > G2 > HYU/KIA > STD", c(th.lab), ALIGN_CENTER);
            cv.text(font_small, 160, 184, "TAP TOP-RIGHT PILL TO LOCK MODEL", c(th.acc), ALIGN_CENTER);
        }
    }
}

void MockupUI::drawDpfMonitor(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    const DpfState &d = v.dpf;
#ifdef EDITH_BMW_SCAN_TEST
    drawBox(cv, 2, 2, 316, 26, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 26)) {
        cv.text(font_bold, 8, 19, "BMW 6F1 DDE8 SCAN (ST7789)", c(th.acc));
        drawBox(cv, 270, 4, 46, 22, th.bg, th.line, 1);
        cv.text(font_small, 293, 19, "BACK", c(th.lab), ALIGN_CENTER);
    }
    drawBox(cv, 2, 32, 316, 184, th.panel, th.line, th.lw);
    static const char *const kBmwLbls[DpfState::BMW_SCAN_N] = {
        "F45C OIL", "582C SOOT", "582D ASH", "5812 TPRE",
        "5830 DIST", "4200 DPF0", "4201 DPF1", "4405 DPF2",
        "D100 TMP0", "D101 TMP1", "F47A DIFF", "F47C EGT"
    };
    for (int i = 0; i < DpfState::BMW_SCAN_N; i++) {
        int ry = 46 + i * 14;
        if (!cv.hit(4, ry - 11, 312, 14)) continue;
        bool hit = (d.bmwHitMask & (1u << i)) != 0;
        const char *val = d.bmwRaw[i][0] ? d.bmwRaw[i] : "...";
        cv.text(font_small, 10, ry, kBmwLbls[i], c(hit ? th.segMid : th.txt));
        cv.text(font_small, 310, ry, val, c(hit ? th.segMid : th.lab), ALIGN_RIGHT);
    }
    return;
#endif
    static const char *const kProfShort[DPF_PROF_COUNT] = { "AUTO", "RENAULT", "VAG TDI", "MAZDA D", "FORD D", "OPEL D", "TOY D", "STD OBD" };
    const char *actLbl = (d.activeProf > 0 && d.activeProf < DPF_PROF_COUNT) ? kProfShort[d.activeProf] : "PROBING";

    // Header bar (Pure AUTO mode — no manual profile selector pill)
    drawBox(cv, 2, 2, 316, 26, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 26)) {
        char hdr[32];
        snprintf(hdr, sizeof hdr, "DPF (%s)", actLbl);
        cv.text(font_bold, 8, 19, hdr, c(th.acc));
        drawBox(cv, 270, 4, 46, 22, th.bg, th.line, 1);
        cv.text(font_small, 293, 19, "BACK", c(th.lab), ALIGN_CENTER);
    }

    char b1[48], b2[24];
    // Card 1: Soot Load
    drawBox(cv, 2, 32, 102, 60, th.panel, th.line, th.lw);
    if (cv.hit(2, 32, 102, 60)) {
        cv.text(font_small, 8, 46, "SOOT MASS", c(th.lab));
        if (d.hasSoot) snprintf(b1, sizeof b1, "%.1fg", (double)d.sootG);
        else strcpy(b1, "--");
        uint32_t sCol = (!d.hasSoot) ? th.lab : (d.sootPct < 60.0f ? th.segMid : (d.sootPct < 85.0f ? th.warn : th.bad));
        cv.text(font_num18, 53, 72, b1, c(sCol), ALIGN_CENTER);
        cv.fillRect(8, 80, 90, 6, c(th.track));
        if (d.hasSoot) {
            int bw = clampi((int)(90.0f * clampf(d.sootPct / 100.0f, 0.0f, 1.0f)), 2, 90);
            cv.fillRect(8, 80, bw, 6, c(sCol));
        }
    }

    // Card 2: Diff Pressure
    drawBox(cv, 109, 32, 102, 60, th.panel, th.line, th.lw);
    if (cv.hit(109, 32, 102, 60)) {
        cv.text(font_small, 115, 46, "DIFF PRESS", c(th.lab));
        if (d.hasDiffP) snprintf(b1, sizeof b1, "%.0f", (double)d.diffMbar);
        else strcpy(b1, "--");
        uint32_t pCol = (!d.hasDiffP) ? th.lab : (d.diffMbar < 35.0f ? th.segMid : (d.diffMbar < 80.0f ? th.warn : th.bad));
        cv.text(font_num18, 160, 71, b1, c(pCol), ALIGN_CENTER);
        cv.text(font_small, 160, 86, "mbar / hPa", c(th.lab), ALIGN_CENTER);
    }

    // Card 3: DPF Temp
    drawBox(cv, 216, 32, 102, 60, th.panel, th.line, th.lw);
    if (cv.hit(216, 32, 102, 60)) {
        cv.text(font_small, 222, 46, "DPF TEMP", c(th.lab));
        if (d.hasTemp) snprintf(b1, sizeof b1, "%.0f%s", (double)(fahr_ ? cToF(d.tempC) : d.tempC), fahr_ ? "F" : "C");
        else strcpy(b1, "--");
        uint32_t tCol = (!d.hasTemp) ? th.lab : (d.tempC >= 520.0f ? th.bad : (d.tempC >= 380.0f ? th.warn : th.txt));
        cv.text(font_num18, 267, 71, b1, c(tCol), ALIGN_CENTER);
        cv.text(font_small, 267, 86, d.regenActive ? "REGEN ACTIVE!" : "EXHAUST", c(d.regenActive ? th.bad : th.lab), ALIGN_CENTER);
    }

    // Bottom status & interval card
    uint32_t stBorder = d.regenActive ? th.bad : ((d.hasSoot && d.sootPct >= 85.0f) ? th.warn : th.line);
    drawBox(cv, 2, 96, 316, 116, th.panel, stBorder, th.lw);
    if (cv.hit(2, 96, 316, 116)) {
        if (d.hasSoot || d.hasDiffP || d.hasTemp) {
            const char *stMsg = d.regenActive ? "ACTIVE REGEN - DO NOT STOP!"
                              : (d.hasSoot && d.sootPct >= 85.0f) ? "DPF NEAR FULL - REGEN SOON"
                              : "DPF STATUS: NORMAL";
            uint32_t stCol = d.regenActive ? th.bad : ((d.hasSoot && d.sootPct >= 85.0f) ? th.warn : th.segMid);
            cv.text(font_bold, 160, 118, stMsg, c(stCol), ALIGN_CENTER);

            if (d.hasDist) snprintf(b1, sizeof b1, "SINCE REGEN: %.0f km", (double)d.distKm);
            else if (d.hasSoot) snprintf(b1, sizeof b1, "SOOT LOAD: %.0f%%", (double)d.sootPct);
            else strcpy(b1, "SINCE REGEN: --");
            cv.text(font_bold, 14, 150, b1, c(th.txt));

            if (d.hasMeas) snprintf(b2, sizeof b2, "MEAS: %.1fg", (double)d.sootMeasG);
            else if (d.hasSoot) snprintf(b2, sizeof b2, "%.0f%%", (double)d.sootPct);
            else strcpy(b2, "J1979");
            cv.text(font_small, 308, 150, b2, c(th.acc), ALIGN_RIGHT);

            float cltDisp = v.has[MKP_COOL] ? (fahr_ ? cToF(v.val[MKP_COOL]) : v.val[MKP_COOL]) : 0.0f;
            float bstBar  = v.has[MKP_BOOST] ? v.val[MKP_BOOST] : 0.0f;
            if (boostPsi_) {
                snprintf(b1, sizeof b1, "COOLANT: %.0f%s    BOOST: %+.1f PSI",
                         (double)cltDisp, fahr_ ? "F" : "C", (double)(bstBar * 14.5038f));
            } else {
                snprintf(b1, sizeof b1, "COOLANT: %.0f%s    BOOST: %+.2f bar",
                         (double)cltDisp, fahr_ ? "F" : "C", (double)bstBar);
            }
            cv.text(font_small, 14, 184, b1, c(th.lab));
        } else {
            cv.text(font_bold, 160, 138, v.stale ? "WAIT FOR OBD / ENABLE SIM" : "PROBING DIESEL ECU...", c(th.txt), ALIGN_CENTER);
            cv.text(font_small, 160, 164, "AUTO: RENAULT > VAG > MAZDA > STD", c(th.lab), ALIGN_CENTER);
            cv.text(font_small, 160, 186, "AUTO-DETECTING DPF SENSORS", c(th.acc), ALIGN_CENTER);
        }
    }
}

static void strokeRoundCard(Canvas &cv, int x, int y, int w, int h, int r, uint32_t fill, uint32_t stroke) {
    if (!cv.hit(x, y, w, h)) return;
    fillRoundBox(cv, x, y, w, h, r, rgb565(stroke));
    if (w > 2 && h > 2) {
        fillRoundBox(cv, x + 1, y + 1, w - 2, h - 2, (r > 1) ? (r - 1) : 0, rgb565(fill));
    }
}

static void drawIosToggle(Canvas &cv, int x, int y, bool on, uint32_t acc, uint32_t onAcc, uint32_t track) {
    if (!cv.hit(x - 2, y - 2, 36, 20)) return;
    fillRoundBox(cv, x, y, 32, 16, 8, rgb565(on ? acc : track));
    float kx = on ? (float)(x + 24) : (float)(x + 8);
    cv.fillCircle(kx, (float)(y + 8), 5.5f, rgb565(on ? onAcc : 0xCBD5E1));
}

static void drawSetupRailIcon(Canvas &cv, int cx, int cy, int tab, uint16_t col) {
    if (!cv.hit(cx - 10, cy - 10, 20, 20)) return;
    if (tab == 0) {
        // LOOK: 2x2 swatch tiles (clean, unmistakable display/theme icon)
        cv.fillRect(cx - 6, cy - 6, 5, 5, col);
        cv.strokeRect(cx + 1, cy - 6, 5, 5, col, 1);
        cv.strokeRect(cx - 6, cy + 1, 5, 5, col, 1);
        cv.fillRect(cx + 1, cy + 1, 5, 5, col);
    } else if (tab == 1) {
        // UNIT: ruler box + 3 ticks
        cv.strokeRect(cx - 7, cy - 4, 14, 9, col, 1);
        cv.fillRect(cx - 4, cy - 4, 1, 4, col);
        cv.fillRect(cx,     cy - 4, 1, 5, col);
        cv.fillRect(cx + 4, cy - 4, 1, 4, col);
    } else if (tab == 2) {
        // WARN: triangle + exclamation
        cv.line((float)cx, (float)(cy - 7), (float)(cx - 7), (float)(cy + 6), col);
        cv.line((float)cx, (float)(cy - 7), (float)(cx + 7), (float)(cy + 6), col);
        cv.line((float)(cx - 7), (float)(cy + 6), (float)(cx + 7), (float)(cy + 6), col);
        cv.fillRect(cx - 1, cy - 3, 2, 5, col);
        cv.fillRect(cx - 1, cy + 3, 2, 2, col);
    } else {
        // SYS: gear ring + 8 spokes
        drawThickArc(cv, (float)cx, (float)cy, 4.5f, 1.1f, 0.0f, 6.283f, 16, col);
        for (int s = 0; s < 8; s++) {
            float a = (float)s * 0.785398f;
            float x0 = (float)cx + cosf(a) * 5.2f;
            float y0 = (float)cy + sinf(a) * 5.2f;
            float x1 = (float)cx + cosf(a) * 7.6f;
            float y1 = (float)cy + sinf(a) * 7.6f;
            cv.line(x0, y0, x1, y1, col);
        }
        cv.fillCircle((float)cx, (float)cy, 1.8f, col);
    }
}

void MockupUI::drawSetupSlider(Canvas &cv, int y, float pct, const char *disp, bool active) const {
    const MkTheme &th = T();
    float p = clampf(pct, 0.0f, 1.0f);
    const int tx = 66, tw = 242;
    if (cv.hit(tx - 8, y - 9, tw + 16, 18)) {
        fillRoundBox(cv, tx, y - 4, tw, 8, 4, c(th.track));
        int fillW = (int)(tw * p);
        if (fillW >= 8) {
            fillRoundBox(cv, tx, y - 4, fillW, 8, 4, c(th.acc));
        } else if (fillW > 0) {
            fillRoundBox(cv, tx, y - 4, 8, 8, 4, c(th.acc));
        }
        float kx = (float)(tx + 6) + (float)(tw - 12) * p;
        cv.fillCircle(kx, (float)y, active ? 7.2f : 6.0f, c(th.acc));
        cv.fillCircle(kx, (float)y, active ? 4.0f : 3.0f, c(th.txt));
    }
    if (disp && disp[0]) {
        cv.text(font_bold, 308, y - 15, disp, c(th.acc), ALIGN_RIGHT);
    }
}

void MockupUI::drawSetup(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)v; (void)nowMs;
    const MkTheme &th = T();
    const uint16_t railBg = shade565(c(th.bg), -0.35f);
    const uint16_t activeBg = blend565(42, c(th.acc), c(th.bg));

    // Left vertical icon rail (x=0..53)
    if (cv.hit(0, 0, 54, 218)) {
        cv.fillRect(0, 0, 54, 218, railBg);
        cv.fillRect(53, 0, 1, 218, c(th.line));
        static const char *const kRailLabs[4] = { "LOOK", "UNIT", "WARN", "SYS" };
        for (int t = 0; t < 4; t++) {
            int ty = 4 + t * 52;
            bool on = (setupTab_ == t);
            if (!cv.hit(0, ty, 54, 50)) continue;
            if (on) {
                cv.fillRect(0, ty + 2, 53, 46, activeBg);
                fillRoundBox(cv, 1, ty + 7, 3, 36, 1, c(th.acc));
            } else if (t > 0) {
                cv.fillRect(10, ty, 34, 1, blend565(45, c(th.line), railBg));
            }
            uint16_t ic = c(on ? th.acc : th.lab);
            drawSetupRailIcon(cv, 27, ty + 19, t, ic);
            cv.text(font_small, 27, ty + 41, kRailLabs[t], ic, ALIGN_CENTER);
        }
    }

    // Right content pane header (x=58..316, y=2..21)
    if (cv.hit(56, 0, 264, 24)) {
        static const char *const kHdr[4] = { "LOOK & DISPLAY", "UNITS & GAUGE", "ALERTS & LIMITS", "SYSTEM & TOOLS" };
        cv.text(font_small, 60, 15, kHdr[setupTab_ & 3], c(th.lab));
        cv.text(font_small, 314, 15, "FW v3.13", c(th.acc), ALIGN_RIGHT);
    }

    const int cx = 58, cw = 258, ch = 44;
    for (int i = 0; i < 4; i++) {
        int ry = 24 + i * 48;
        if (!cv.hit(cx, ry, cw, ch)) continue;

        if (setupTab_ == 0) {
            strokeRoundCard(cv, cx, ry, cw, ch, 6, th.panel, th.line);
            if (i == 0) {
                const MkTheme &curMt = (theme_ < MK_THEME_COUNT) ? MK_THEMES[theme_] : customTheme_;
                cv.text(font_small, 65, ry + 26, "THEME", c(th.lab));
                strokeRoundCard(cv, 114, ry + 8, 24, 28, 5, th.bg, th.line);
                cv.text(font_bold, 126, ry + 27, "<", c(th.txt), ALIGN_CENTER);
                strokeRoundCard(cv, 141, ry + 8, 94, 28, 5, th.bg, th.acc);
                cv.fillRect(146, ry + 13, 5, 18, c(curMt.acc));
                cv.fillRect(153, ry + 13, 5, 18, c(curMt.seg));
                const GaugeFont &tf = (strlen(curMt.name) > 6) ? font_small : font_bold;
                cv.text(tf, 196, ry + 26, curMt.name, c(th.txt), ALIGN_CENTER);
                strokeRoundCard(cv, 238, ry + 8, 24, 28, 5, th.bg, th.line);
                cv.text(font_bold, 250, ry + 27, ">", c(th.txt), ALIGN_CENTER);
                bool pro = edithIsProUnlocked();
                strokeRoundCard(cv, 266, ry + 8, 44, 28, 5, th.bg, pro ? th.acc : th.warn);
                cv.text(font_small, 288, ry + 26, pro ? "EDIT" : "PRO", c(pro ? th.acc : th.warn), ALIGN_CENTER);
            } else if (i == 1) {
                static const char *const kDrvNames[10] = {
                    "RING", "CLASSIC", "JDM80S", "OUTRUN", "R34 MFD", "MECHA", "MFD ARC", "GT-7", "GT-7 ICE", "CLSC V2"
                };
                cv.text(font_small, 65, ry + 26, "DRIVE", c(th.lab));
                strokeRoundCard(cv, 114, ry + 8, 24, 28, 5, th.bg, th.line);
                cv.text(font_bold, 126, ry + 27, "<", c(th.txt), ALIGN_CENTER);
                strokeRoundCard(cv, 141, ry + 8, 94, 28, 5, th.bg, th.acc);
                const char *dn = kDrvNames[driveUi_ % 10];
                const GaugeFont &df = (strlen(dn) > 6) ? font_small : font_bold;
                cv.text(df, 188, ry + 26, dn, c(th.txt), ALIGN_CENTER);
                strokeRoundCard(cv, 238, ry + 8, 24, 28, 5, th.bg, th.line);
                cv.text(font_bold, 250, ry + 27, ">", c(th.txt), ALIGN_CENTER);
                char rsl[10];
#if defined(EDITH_MOTO_BUILD)
                int dispScale = (rpmScale_ < 10000) ? 10000 : rpmScale_;
                snprintf(rsl, sizeof rsl, "%dK", dispScale / 1000);
                bool hiScale = (dispScale >= 12000);
#else
                snprintf(rsl, sizeof rsl, "%dK", rpmScale_ / 1000);
                bool hiScale = (rpmScale_ == 5000);
#endif
                strokeRoundCard(cv, 266, ry + 8, 44, 28, 5, hiScale ? th.acc : th.bg, th.acc);
                cv.text(font_bold, 288, ry + 26, rsl, c(hiScale ? th.onAcc : th.acc), ALIGN_CENTER);
            } else if (i == 2) {
#if HAS_LDR
                static const char *const kAutoLbl[3] = { "AUTO:OFF", "AUTO:BL", "AUTO:DAY" };
                uint8_t am = autoLight_ % 3;
                bool showAuto = (am > 0 && dragSlider_ != 0);
                cv.text(font_small, 66, ry + 16, showAuto ? "AUTO BL" : "BRIGHTNESS", c(showAuto ? th.acc : th.lab));
                char b[10];
                if (showAuto) {
                    if (liveBl_ >= 100) snprintf(b, sizeof b, "A100%%");
                    else snprintf(b, sizeof b, "A:%d%%", liveBl_);
                    cv.text(font_bold, 240, ry + 16, b, c(th.acc), ALIGN_RIGHT);
                    drawSetupSlider(cv, ry + 31, (float)(liveBl_ - 10) / 90.0f, nullptr, false);
                } else {
                    snprintf(b, sizeof b, "%d%%", brightness_);
                    cv.text(font_bold, 240, ry + 16, b, c(th.acc), ALIGN_RIGHT);
                    drawSetupSlider(cv, ry + 31, (float)(brightness_ - 10) / 90.0f, nullptr, dragSlider_ == 0);
                }
                strokeRoundCard(cv, 245, ry + 4, 65, 17, 4, am > 0 ? th.acc : th.bg, am > 0 ? th.acc : th.line);
                cv.text(font_small, 277, ry + 16, kAutoLbl[am], c(am > 0 ? th.onAcc : th.lab), ALIGN_CENTER);
#else
                cv.text(font_small, 66, ry + 16, "BRIGHTNESS", c(th.lab));
                char b[10]; snprintf(b, sizeof b, "%d%%", brightness_);
                drawSetupSlider(cv, ry + 31, (float)(brightness_ - 10) / 90.0f, b, dragSlider_ == 0);
#endif
            } else {
#if defined(EDITH_MOTO_BUILD)
                cv.text(font_small, 66, ry + 26, "MOTO PROFILE", c(th.lab));
                cv.text(font_bold, 308, ry + 26, "10K-14K", c(th.acc), ALIGN_RIGHT);
#else
                cv.text(font_small, 66, ry + 26, "IDLE PET (MOCHI)", c(th.lab));
                if (!edithIsProUnlocked()) {
                    cv.text(font_small, 268, ry + 26, "PRO", c(th.warn), ALIGN_RIGHT);
                    drawIosToggle(cv, 276, ry + 14, false, th.acc, th.onAcc, th.track);
                } else {
                    cv.text(font_small, 268, ry + 26, idlePet_ ? "ON" : "OFF", c(idlePet_ ? th.acc : th.lab), ALIGN_RIGHT);
                    drawIosToggle(cv, 276, ry + 14, idlePet_, th.acc, th.onAcc, th.track);
                }
#endif
            }
        } else if (setupTab_ == 1) {
            strokeRoundCard(cv, cx, ry, cw, ch, 6, th.panel, th.line);
            static const char *const kUnitLabs[4] = { "SPEED", "TEMP", "BOOST", "ECON" };
            cv.text(font_small, 66, ry + 26, kUnitLabs[i], c(th.lab));
            strokeRoundCard(cv, 144, ry + 8, 166, 28, 5, th.bg, th.line);
            bool val = (i == 0) ? mph_ : ((i == 1) ? fahr_ : ((i == 2) ? boostPsi_ : econL100_));
            const char *lTxt = (i == 0) ? "KM/H" : ((i == 1) ? "C" : ((i == 2) ? "BAR" : "km/L"));
            const char *rTxt = (i == 0) ? "MPH"  : ((i == 1) ? "F" : ((i == 2) ? "PSI" : "L/100"));
            if (!val) fillRoundBox(cv, 146, ry + 10, 80, 24, 4, c(th.acc));
            else      fillRoundBox(cv, 228, ry + 10, 80, 24, 4, c(th.acc));
            const GaugeFont &uf = (i == 3) ? font_small : font_bold;
            cv.text(uf, 186, ry + 26, lTxt, c(!val ? th.onAcc : th.lab), ALIGN_CENTER);
            cv.text(uf, 268, ry + 26, rTxt, c(val ? th.onAcc : th.lab), ALIGN_CENTER);
        } else if (setupTab_ == 2) {
            strokeRoundCard(cv, cx, ry, cw, ch, 6, th.panel, th.line);
            if (i == 0) {
                cv.text(font_small, 66, ry + 16, "SHIFT RPM", c(th.lab));
                char sb[12]; snprintf(sb, sizeof sb, "%d", shiftRpm_);
#if defined(EDITH_MOTO_BUILD)
                drawSetupSlider(cv, ry + 31, (float)(shiftRpm_ - 3000) / 11000.0f, sb, dragSlider_ == 1);
#else
                drawSetupSlider(cv, ry + 31, (float)(shiftRpm_ - 2000) / 5500.0f, sb, dragSlider_ == 1);
#endif
            } else if (i == 1) {
                cv.text(font_small, 66, ry + 16, "CLT MAX", c(th.lab));
                char cb[12]; snprintf(cb, sizeof cb, "%d%s", fahr_ ? (int)lroundf(cToF((float)alertTemp_)) : alertTemp_, fahr_ ? "F" : "C");
                drawSetupSlider(cv, ry + 31, (float)(alertTemp_ - 95) / 35.0f, cb, dragSlider_ == 2);
            } else if (i == 2) {
                cv.text(font_small, 66, ry + 16, "LOW VOLT", c(th.lab));
                char vb[12]; snprintf(vb, sizeof vb, "%.1fV", (double)lowVolt_);
                drawSetupSlider(cv, ry + 31, (lowVolt_ - 10.8f) / 2.0f, vb, dragSlider_ == 3);
            } else {
                cv.text(font_small, 66, ry + 26, "AI ALERT", c(th.lab));
                drawIosToggle(cv, 146, ry + 14, aiAlert_, th.acc, th.onAcc, th.track);
                cv.fillRect(188, ry + 10, 1, 24, c(th.line));
                uint32_t wCol = warmGuard_ ? 0x38BDF8 : th.line;
                strokeRoundCard(cv, 196, ry + 8, 112, 28, 5, th.bg, wCol);
                cv.text(font_small, 252, ry + 26, "WARM GUARD", c(warmGuard_ ? 0x38BDF8 : th.lab), ALIGN_CENTER);
            }
        } else {
            if (i == 0) {
                strokeRoundCard(cv, cx, ry, cw, ch, 6, th.panel, th.line);
                cv.text(font_small, 66, ry + 26, "GEAR IND", c(th.lab));
                strokeRoundCard(cv, 144, ry + 8, 166, 28, 5, th.bg, th.line);
                static const char *const gLbl[3] = { "OFF", "BOX", "STRIP" };
                for (int g = 0; g < 3; g++) {
                    int gx = 146 + g * 55;
                    bool on = (gearUi_ == g);
                    if (on) fillRoundBox(cv, gx, ry + 10, 52, 24, 4, c(th.acc));
                    cv.text(font_small, gx + 26, ry + 26, gLbl[g], c(on ? th.onAcc : th.lab), ALIGN_CENTER);
                }
            } else if (i == 1) {
                strokeRoundCard(cv, cx, ry, cw, ch, 6, th.panel, th.line);
                strokeRoundCard(cv, 64, ry + 8, 110, 28, 5, th.bg, th.line);
                if (!simMode_) fillRoundBox(cv, 66, ry + 10, 52, 24, 4, c(th.acc));
                else           fillRoundBox(cv, 120, ry + 10, 52, 24, 4, c(th.warn));
                cv.text(font_small, 92, ry + 26, "OBD", c(!simMode_ ? th.onAcc : th.lab), ALIGN_CENTER);
                cv.text(font_small, 146, ry + 26, "SIM", c(simMode_ ? th.onAcc : th.lab), ALIGN_CENTER);

                strokeRoundCard(cv, 182, ry + 8, 128, 28, 5, th.bg, th.line);
                if (!flip180_) fillRoundBox(cv, 184, ry + 10, 61, 24, 4, c(th.acc));
                else           fillRoundBox(cv, 247, ry + 10, 61, 24, 4, c(th.acc));
                cv.text(font_small, 214, ry + 26, "0 DEG", c(!flip180_ ? th.onAcc : th.lab), ALIGN_CENTER);
                cv.text(font_small, 277, ry + 26, "180 DEG", c(flip180_ ? th.onAcc : th.lab), ALIGN_CENTER);
            } else if (i == 2) {
                SvcStatus svcSt = svc_.worstStatus();
                uint32_t svcCol = (svcSt == SVC_DUE) ? th.bad : ((svcSt == SVC_SOON) ? th.warn : th.acc);
                uint32_t svcBg  = (svcSt == SVC_DUE) ? th.bad : th.panel;
                strokeRoundCard(cv, 58, ry, 126, ch, 6, svcBg, svcCol);
                cv.fillCircle(80.0f, (float)(ry + 22), 3.0f, c((svcSt == SVC_DUE) ? 0xffffff : svcCol));
                cv.text(font_bold, 128, ry + 26, (svcSt == SVC_DUE) ? "SVC!" : "SERVICE", c((svcSt == SVC_DUE) ? 0xffffff : svcCol), ALIGN_CENTER);

                strokeRoundCard(cv, 190, ry, 126, ch, 6, th.panel, th.acc);
                cv.text(font_bold, 253, ry + 26, "GEAR CAL", c(th.acc), ALIGN_CENTER);
            } else {
                bool proOk = edithIsProUnlocked();
                uint32_t wifiCol = proOk ? th.segMid : th.warn;
#if !defined(TOUCH_CST816)
                strokeRoundCard(cv, 58, ry, 126, ch, 6, th.panel, wifiCol);
                cv.text(font_bold, 121, ry + 26, "WI-FI", c(wifiCol), ALIGN_CENTER);
                strokeRoundCard(cv, 190, ry, 126, ch, 6, th.panel, th.warn);
                cv.text(font_bold, 253, ry + 26, "TOUCH CAL", c(th.warn), ALIGN_CENTER);
#else
                strokeRoundCard(cv, 58, ry, 258, ch, 6, th.panel, wifiCol);
                cv.text(font_bold, 187, ry + 26, proOk ? "WI-FI PORTAL" : "WI-FI (PRO)", c(wifiCol), ALIGN_CENTER);
#endif
            }
        }
    }
}

void MockupUI::drawWarmup(Canvas &cv) {
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 28)) {
        cv.text(font_bold, 10, 20, "ENGINE WARM-UP GUARD", c(0x38BDF8));
        drawBox(cv, 256, 5, 58, 22, th.panel, th.acc, 1);
        cv.text(font_bold, 285, 20, "BACK", c(th.acc), ALIGN_CENTER);
    }

    // Row 0: Guard ON/OFF
    if (cv.hit(2, 36, 316, 48)) {
        drawBox(cv, 2, 36, 316, 48, th.panel, th.line, th.lw);
        cv.text(font_bold, 12, 65, "WARM-UP GUARD", c(th.txt));
        drawBox(cv, 204, 46, 102, 28, warmGuard_ ? 0x38BDF8 : th.bg, warmGuard_ ? 0x38BDF8 : th.line, 1);
        cv.text(font_bold, 255, 65, warmGuard_ ? "ON" : "OFF", c(warmGuard_ ? 0x080810 : th.lab), ALIGN_CENTER);
    }

    // Row 1: Warm Target Temp (65..90 C)
    if (cv.hit(2, 90, 316, 48)) {
        drawBox(cv, 2, 90, 316, 48, th.panel, th.line, th.lw);
        cv.text(font_bold, 12, 119, "READY TEMP", c(th.txt));
        drawBox(cv, 162, 100, 34, 28, th.bg, th.line, 1);
        cv.text(font_bold, 179, 119, "<", c(th.txt), ALIGN_CENTER);
        char tb[12];
        snprintf(tb, sizeof tb, "%d%s", fahr_ ? (int)lroundf(cToF((float)warmTargetC_)) : warmTargetC_, fahr_ ? "F" : "C");
        drawBox(cv, 200, 100, 68, 28, th.bg, 0x38BDF8, 1);
        cv.text(font_bold, 234, 119, tb, c(th.txt), ALIGN_CENTER);
        drawBox(cv, 272, 100, 34, 28, th.bg, th.line, 1);
        cv.text(font_bold, 289, 119, ">", c(th.txt), ALIGN_CENTER);
    }

    // Row 2: Cold Rev Warning (OFF / 2500..4500 RPM)
    if (cv.hit(2, 144, 316, 48)) {
        drawBox(cv, 2, 144, 316, 48, th.panel, th.line, th.lw);
        cv.text(font_bold, 12, 173, "COLD REV WARN", c(th.txt));
        drawBox(cv, 162, 154, 34, 28, th.bg, th.line, 1);
        cv.text(font_bold, 179, 173, "<", c(th.txt), ALIGN_CENTER);
        char rb[12];
        if (coldRevRpm_ <= 0) strcpy(rb, "OFF");
        else snprintf(rb, sizeof rb, "%d", coldRevRpm_);
        drawBox(cv, 200, 154, 68, 28, th.bg, coldRevRpm_ > 0 ? 0x38BDF8 : th.line, 1);
        cv.text(font_bold, 234, 173, rb, c(coldRevRpm_ > 0 ? th.txt : th.lab), ALIGN_CENTER);
        drawBox(cv, 272, 154, 34, 28, th.bg, th.line, 1);
        cv.text(font_bold, 289, 173, ">", c(th.txt), ALIGN_CENTER);
    }

    if (cv.hit(2, 196, 316, 20)) {
        cv.text(font_small, 160, 210, "AUTO WATER + OIL TEMP (015C) WHEN SUPPORTED", c(th.lab), ALIGN_CENTER);
    }
}

void MockupUI::drawTripInsights(Canvas &cv, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();

    // Header
    drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 28)) {
        cv.text(font_bold, 10, 20, "AI TRIP & INSIGHTS", c(th.acc));
        drawBox(cv, 256, 5, 58, 22, th.panel, th.acc, 1);
        cv.text(font_bold, 285, 20, "BACK", c(th.acc), ALIGN_CENTER);
    }

    // Row 1: Eco Score Card (left) & Health / Crank Card (right)
    uint8_t eco = ai_.ecoScore();
    uint32_t ecoCol = (eco >= 80) ? th.segMid : (eco >= 55 ? th.warn : th.bad);
    drawBox(cv, 2, 34, 156, 48, th.panel, ecoCol, 1);
    if (cv.hit(2, 34, 156, 48)) {
        cv.text(font_small, 10, 49, "ECO STYLE", c(th.lab));
        cv.text(font_small, 150, 49, ai_.ecoStyle(), c(ecoCol), ALIGN_RIGHT);
        char eb[12]; snprintf(eb, sizeof eb, "%u%%", (unsigned)eco);
        draw7SegStr(cv, eb, 10, 76, 18, c(ecoCol), ALIGN_LEFT, false);
        cv.fillRect(72, 65, 76, 6, c(th.track));
        cv.fillRect(72, 65, (76 * eco) / 100, 6, c(ecoCol));
    }

    uint8_t hl = ai_.healthScore();
    uint32_t hlCol = (hl >= 80) ? th.segMid : (hl >= 50 ? th.warn : th.bad);
    drawBox(cv, 162, 34, 156, 48, th.panel, hlCol, 1);
    if (cv.hit(162, 34, 156, 48)) {
        cv.text(font_small, 170, 49, "AI HEALTH", c(th.lab));
        const char *cgStr = (ai_.crankGrade() == CRANK_GOOD) ? "CRK:OK"
                          : (ai_.crankGrade() == CRANK_WEAK) ? "CRK:WK"
                          : (ai_.crankGrade() == CRANK_REPLACE) ? "CRK:BAD" : "CRK:--";
        cv.text(font_small, 310, 49, cgStr, c(hlCol), ALIGN_RIGHT);
        char hb[12]; snprintf(hb, sizeof hb, "%u%%", (unsigned)hl);
        draw7SegStr(cv, hb, 170, 76, 18, c(hlCol), ALIGN_LEFT, false);
        cv.fillRect(232, 65, 76, 6, c(th.track));
        cv.fillRect(232, 65, (76 * hl) / 100, 6, c(hlCol));
    }

    // Row 2: Trip Summary Metrics
    drawBox(cv, 2, 86, 316, 58, th.panel, th.line, th.lw);
    if (cv.hit(2, 86, 316, 58)) {
        uint32_t sec = ai_.tripDriveMs() / 1000;
        uint32_t mm = sec / 60, ss = sec % 60;
        char l1[44], l2[44];
        snprintf(l1, sizeof l1, "DIST:%.2fKM   TIME:%lu:%02lu   MAX:%d%s",
                 (double)(mph_ ? ai_.tripDistKm() * 0.621371f : ai_.tripDistKm()),
                 (unsigned long)mm, (unsigned long)ss,
                 (int)lroundf(mph_ ? ai_.tripMaxSpeed() * 0.621371f : (float)ai_.tripMaxSpeed()),
                 mph_ ? "MPH" : "K");
        char bst[14] = "--";
        if (ai_.tripHasBoost()) snprintf(bst, sizeof bst, "%.2fB", (double)ai_.tripMaxBoost());
        char bv[10] = "--";
        if (ai_.tripMinVolt() < 50.0f) snprintf(bv, sizeof bv, "%.1fV", (double)ai_.tripMinVolt());
        snprintf(l2, sizeof l2, "MAX CLT:%d%s   BST:%s   MIN BAT:%s",
                 (int)lroundf(fahr_ ? cToF(ai_.tripMaxCoolC()) : ai_.tripMaxCoolC()),
                 fahr_ ? "F" : "C", bst, bv);
        cv.text(font_small, 10, 102, "TRIP SUMMARY", c(th.acc));
        if (ai_.tripAvgKml() > 0.1f) {
            char fe[28];
            if (mph_) snprintf(fe, sizeof fe, "AVG:%.1fMPG (%.1fL)", (double)(ai_.tripAvgKml() * 2.35215f), (double)ai_.tripFuelL());
            else if (econL100_) snprintf(fe, sizeof fe, "AVG:%.1fL/100 (%.1fL)", (double)clampf(100.0f / ai_.tripAvgKml(), 0.0f, 99.9f), (double)ai_.tripFuelL());
            else snprintf(fe, sizeof fe, "AVG:%.1fKM/L (%.1fL)", (double)ai_.tripAvgKml(), (double)ai_.tripFuelL());
            cv.text(font_small, 310, 102, fe, c(th.segMid), ALIGN_RIGHT);
        }
        cv.text(font_small, 10, 120, l1, c(th.txt));
        cv.text(font_small, 10, 136, l2, c(th.txt));
    }

    // Row 3: AI Auto-Learn Gear Ratios (G1..G6) + Controls
    drawBox(cv, 2, 148, 316, 64, th.panel, th.line, th.lw);
    if (cv.hit(2, 148, 316, 64)) {
        cv.text(font_small, 10, 163, "AI AUTO-GEAR CLUSTERS", c(th.acc));
        for (int i = 0; i < gears_; i++) {
            int gx = 10 + i * 50;
            char gb[12];
            snprintf(gb, sizeof gb, "G%d:%.0f", i + 1, (double)ratios_[i]);
            cv.text(font_small, gx, 179, gb, c(learned_[i] ? th.segMid : th.lab));
        }
        drawBox(cv, 8, 186, 102, 22, autoGear_ ? th.acc : th.panel, autoGear_ ? th.acc : th.line, 1);
        cv.text(font_bold, 59, 201, autoGear_ ? "GEAR:ON" : "GEAR:OFF",
                c(autoGear_ ? th.onAcc : th.lab), ALIGN_CENTER);
        char tb[16]; snprintf(tb, sizeof tb, "TANK:%dL", tankL_);
        drawBox(cv, 114, 186, 96, 22, th.panel, th.acc, 1);
        cv.text(font_bold, 162, 201, tb, c(th.acc), ALIGN_CENTER);
        drawBox(cv, 214, 186, 96, 22, th.panel, th.bad, 1);
        cv.text(font_bold, 262, 201, "RESET TRIP", c(th.bad), ALIGN_CENTER);
    }
}

void MockupUI::drawService(Canvas &cv, uint32_t nowMs) {
    const MkTheme &th = T();

    if (svcSel_ < 0 || svcSel_ >= SVC_COUNT) {
        // List View: 4 configurable maintenance items with 1-tap ON/OFF toggle
        drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
        if (cv.hit(2, 2, 316, 28)) {
            cv.text(font_bold, 8, 20, "SERVICE", c(th.acc));
            char tot[24];
            snprintf(tot, sizeof tot, "%luKM %luH", (unsigned long)svc_.totalKm(), (unsigned long)svc_.totalEngHours());
            cv.text(font_small, 248, 19, tot, c(th.lab), ALIGN_RIGHT);
            drawBox(cv, 256, 5, 58, 22, th.panel, th.acc, 1);
            cv.text(font_bold, 285, 20, "BACK", c(th.acc), ALIGN_CENTER);
        }

        for (int i = 0; i < SVC_COUNT; i++) {
            int y = 34 + i * 44;
            if (!cv.hit(2, y, 316, 41)) continue;
            const SvcItem &it = svc_.item(i);
            SvcStatus st = svc_.status(i);
            uint32_t barCol = (st == SVC_DUE) ? th.bad : ((st == SVC_SOON) ? th.warn : ((st == SVC_OK) ? th.segMid : th.track));
            uint32_t bdrCol = (st == SVC_DUE) ? th.bad : ((st == SVC_SOON) ? th.warn : ((st == SVC_OK) ? th.line : th.track));

            drawBox(cv, 2, y, 316, 41, th.panel, bdrCol, th.lw);

            char nm[24];
            if (it.resetCount > 0) snprintf(nm, sizeof nm, "%s #%u", svc_.itemName(i), (unsigned)it.resetCount);
            else strlcpy(nm, svc_.itemName(i), sizeof nm);
            cv.text(font_bold, 10, y + 17, nm, c(it.enabled ? th.txt : th.dimV));

            char sb[24];
            uint32_t stCol = th.dimV;
            int32_t rem = svc_.remainingKm(i);
            if (st == SVC_OFF) {
                strlcpy(sb, "PAUSED", sizeof sb);
                stCol = th.dimV;
            } else if (st == SVC_DUE) {
                snprintf(sb, sizeof sb, "DUE +%ldKM", (long)(-rem));
                stCol = th.bad;
            } else if (st == SVC_SOON) {
                snprintf(sb, sizeof sb, "SOON %ldKM", (long)rem);
                stCol = th.warn;
            } else {
                snprintf(sb, sizeof sb, "LEFT %ldKM", (long)rem);
                stCol = th.segMid;
            }
            cv.text(font_small, 246, y + 17, sb, c(stCol), ALIGN_RIGHT);

            cv.fillRect(10, y + 25, 236, 8, c(th.track));
            int fw = (int)lroundf(236.0f * svc_.progress(i));
            if (fw > 0) cv.fillRect(10, y + 25, fw, 8, c(barCol));

            drawBox(cv, 254, y + 7, 58, 27, it.enabled ? th.acc : th.bg, it.enabled ? th.acc : th.line, 1);
            cv.text(font_bold, 283, y + 25, it.enabled ? "ON" : "OFF", c(it.enabled ? th.onAcc : th.lab), ALIGN_CENTER);
        }
        return;
    }

    // Detail Editor View for selected service item
    const int idx = svcSel_;
    const SvcItem &it = svc_.item(idx);
    SvcStatus st = svc_.status(idx);
    uint32_t bdrCol = (st == SVC_DUE) ? th.bad : ((st == SVC_SOON) ? th.warn : ((st == SVC_OK) ? th.acc : th.line));
    uint32_t barCol = (st == SVC_DUE) ? th.bad : ((st == SVC_SOON) ? th.warn : ((st == SVC_OK) ? th.segMid : th.track));

    drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 28)) {
        char hdr[28];
        snprintf(hdr, sizeof hdr, "EDIT: %s", svc_.itemName(idx));
        cv.text(font_bold, 8, 20, hdr, c(th.acc));
        drawBox(cv, 256, 5, 58, 22, th.panel, th.acc, 1);
        cv.text(font_bold, 285, 20, "LIST", c(th.acc), ALIGN_CENTER);
    }

    drawBox(cv, 2, 34, 316, 54, th.panel, bdrCol, th.lw);
    if (cv.hit(2, 34, 316, 54)) {
        char ub[32], lb[32], cb[16];
        snprintf(ub, sizeof ub, "USED: %lu / %lu KM", (unsigned long)svc_.usedKm(idx), (unsigned long)it.intervalKm);
        snprintf(cb, sizeof cb, "LOG #%u", (unsigned)it.resetCount);
        cv.text(font_bold, 10, 51, ub, c(it.enabled ? th.txt : th.dimV));
        cv.text(font_small, 310, 51, cb, c(th.lab), ALIGN_RIGHT);

        int32_t rem = svc_.remainingKm(idx);
        uint32_t remCol = th.segMid;
        if (!it.enabled) {
            strlcpy(lb, "ALERT: OFF (PAUSED)", sizeof lb);
            remCol = th.dimV;
        } else if (rem <= 0) {
            snprintf(lb, sizeof lb, "OVERDUE: +%ld KM", (long)(-rem));
            remCol = th.bad;
        } else {
            snprintf(lb, sizeof lb, "REMAINING: %ld KM", (long)rem);
            remCol = (st == SVC_SOON) ? th.warn : th.segMid;
        }
        cv.text(font_small, 10, 67, lb, c(remCol));

        cv.fillRect(10, 75, 300, 7, c(th.track));
        int fw = (int)lroundf(300.0f * svc_.progress(idx));
        if (fw > 0) cv.fillRect(10, 75, fw, 7, c(barCol));
    }

    // Row A: Enable toggle + Interval presets
    if (cv.hit(0, 92, 320, 34)) {
        drawBox(cv, 2, 92, 96, 34, it.enabled ? th.acc : th.panel, it.enabled ? th.acc : th.line, 1);
        cv.text(font_bold, 50, 113, it.enabled ? "STAT: ON" : "STAT: OFF", c(it.enabled ? th.onAcc : th.lab), ALIGN_CENTER);
        drawBox(cv, 102, 92, 104, 34, th.panel, th.acc, 1);
        cv.text(font_bold, 154, 113, "INT -", c(th.acc), ALIGN_CENTER);
        drawBox(cv, 210, 92, 108, 34, th.panel, th.acc, 1);
        cv.text(font_bold, 264, 113, "INT +", c(th.acc), ALIGN_CENTER);
    }

    // Row B: Manual odometer adjustment (-500, -100, +100, +500 km)
    if (cv.hit(0, 130, 320, 36)) {
        static const char *const kAdjLbl[4] = { "-500", "-100", "+100", "+500" };
        for (int b = 0; b < 4; b++) {
            int bx = 2 + b * 80;
            drawBox(cv, bx, 130, 76, 36, th.panel, th.line, 1);
            cv.text(font_bold, bx + 38, 153, kAdjLbl[b], c(th.txt), ALIGN_CENTER);
        }
    }

    // Row C: 2-tap Log Serviced + Done
    if (cv.hit(0, 170, 320, 40)) {
        bool rstConf = (svcResetTapMs_ != 0 && (nowMs - svcResetTapMs_) < 3000);
        drawBox(cv, 2, 170, 212, 40, rstConf ? th.segMid : th.panel, rstConf ? th.txt : th.segMid, 1);
        cv.text(font_bold, 108, 195, rstConf ? "CONFIRM LOGGED?" : "LOG SERVICED (0KM)", c(rstConf ? th.onAcc : th.segMid), ALIGN_CENTER);
        drawBox(cv, 218, 170, 100, 40, th.panel, th.acc, 1);
        cv.text(font_bold, 268, 195, "DONE", c(th.acc), ALIGN_CENTER);
    }
}

void MockupUI::drawGearCal(Canvas &cv, const MkView &v, uint32_t nowMs) {
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 40, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 40)) {
        cv.text(font_bold, 8, 17, "GEAR CALIBRATION", c(th.acc));
        float r = stableRatio(v, nowMs);
        char rb[32]; snprintf(rb, sizeof rb, "R %.2f km/h@1k", (double)r);
        cv.text(font_small, 8, 33, rb, c(r > 0.1f ? th.segMid : th.lab));
    }
    const int perCol = (gears_ > 6) ? 4 : 3;
    const int rowStep = (gears_ > 6) ? 32 : 42;
    const int rowH = (gears_ > 6) ? 30 : 38;
    const int yBase = (gears_ > 6) ? 44 : 46;
    for (int i = 0; i < gears_; i++) {
        int col = i / perCol, x = 2 + col * 159, y = yBase + (i % perCol) * rowStep, w = 157, h = rowH;
        if (!cv.hit(x, y, w, h)) continue;
        bool cur = (v.gear == i + 1);
        drawBox(cv, x, y, w, h, th.panel, cur ? th.acc : th.line, cur ? 2 : th.lw);
        char gn[4], gr[12];
        snprintf(gn, sizeof gn, "G%d", i + 1);
        snprintf(gr, sizeof gr, "%.2f", (double)ratios_[i]);
        cv.text(font_bold, x + 8, y + (h > 34 ? 24 : 20), gn, c(cur ? th.acc : th.txt));
        cv.text(font_small, x + 46, y + (h > 34 ? 18 : 17), gr, c(learned_[i] ? th.acc : th.lab));
        drawBox(cv, x + w - 48, y + (h > 34 ? 8 : 4), 42, 22, th.panel, th.acc, 1);
        cv.text(font_bold, x + w - 27, y + (h > 34 ? 23 : 19), "SET", c(th.acc), ALIGN_CENTER);
    }
    if (cv.hit(0, 174, 320, 42)) {
        char gb[16]; snprintf(gb, sizeof gb, "GEARS:%d", gears_);
        drawBox(cv, 2, 176, 104, 28, th.panel, th.acc, 1);
        cv.text(font_bold, 54, 194, gb, c(th.acc), ALIGN_CENTER);
        drawBox(cv, 108, 176, 104, 28, th.panel, th.bad, 1);
        cv.text(font_bold, 160, 194, "RESET", c(th.bad), ALIGN_CENTER);
        drawBox(cv, 214, 176, 104, 28, th.panel, th.segMid, 1);
        cv.text(font_bold, 266, 194, "DONE", c(th.segMid), ALIGN_CENTER);
    }
}

void MockupUI::drawPortal(Canvas &cv, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 28)) {
        cv.text(font_bold, 10, 20, "WIFI QR PORTAL", c(th.acc));
        cv.text(font_small, 308, 20, "PRO SETUP", c(th.segMid), ALIGN_RIGHT);
    }

    // Left: Crisp QR Code Card (29x29 modules * 4px = 116x116 + 10px quiet zone)
    if (cv.hit(12, 36, 136, 136)) {
        cv.fillRect(12, 36, 136, 136, 0xFFFF);
        QRCode qr;
        uint8_t qrData[128]; // >= qrcode_getBufferSize(3) (106 bytes)
        const char *payload = portalUrlQr_ ? "http://192.168.4.1/" : "WIFI:T:nopass;S:EDITH-SETUP;;";
        qrcode_initText(&qr, qrData, 3, ECC_LOW, payload);
        const int scale = 4;
        const int ox = 12 + (136 - qr.size * scale) / 2;
        const int oy = 36 + (136 - qr.size * scale) / 2;
        for (uint8_t qy = 0; qy < qr.size; qy++) {
            for (uint8_t qx = 0; qx < qr.size; qx++) {
                if (qrcode_getModule(&qr, qx, qy)) {
                    cv.fillRect(ox + qx * scale, oy + qy * scale, scale, scale, 0x0000);
                }
            }
        }
    }

    if (cv.hit(12, 176, 136, 32)) {
        drawBox(cv, 12, 176, 136, 32, th.panel, th.acc, 1);
        cv.text(font_small, 80, 196, portalUrlQr_ ? "QR: OPEN URL" : "QR: JOIN WIFI", c(th.acc), ALIGN_CENTER);
    }

    // Right: Connection details & Exit button
    drawBox(cv, 156, 36, 156, 126, th.panel, th.line, th.lw);
    if (cv.hit(156, 36, 156, 126)) {
        cv.text(font_small, 164, 54, "1. JOIN WI-FI AP:", c(th.lab));
        cv.text(font_bold, 164, 72, "EDITH-SETUP", c(th.acc));
        cv.text(font_small, 164, 96, "2. OPEN BROWSER:", c(th.lab));
        cv.text(font_bold, 164, 114, "192.168.4.1", c(th.segMid));
        char cb[24];
        snprintf(cb, sizeof cb, "CLIENTS: %d", portalClients_);
        cv.text(font_bold, 164, 144, cb, c(portalClients_ > 0 ? th.segMid : th.warn));
    }

    if (cv.hit(156, 168, 156, 40)) {
        drawBox(cv, 156, 168, 156, 40, th.panel, th.bad, 1);
        cv.text(font_bold, 234, 193, "EXIT & REBOOT", c(th.bad), ALIGN_CENTER);
    }
}

static void drawCustRailIcon(Canvas &cv, int cx, int cy, int tab, uint16_t col) {
    if (!cv.hit(cx - 10, cy - 10, 20, 20)) return;
    if (tab == 0) {
        // COLOR: 2x2 swatch tiles
        cv.fillRect(cx - 6, cy - 6, 5, 5, col);
        cv.strokeRect(cx + 1, cy - 6, 5, 5, col, 1);
        cv.strokeRect(cx - 6, cy + 1, 5, 5, col, 1);
        cv.fillRect(cx + 1, cy + 1, 5, 5, col);
    } else if (tab == 1) {
        // CARDS: 2 small top cards + 1 bottom card
        cv.strokeRect(cx - 7, cy - 6, 6, 5, col, 1);
        cv.strokeRect(cx + 1, cy - 6, 6, 5, col, 1);
        cv.strokeRect(cx - 7, cy + 1, 14, 5, col, 1);
    } else {
        // FX: crisp lightning bolt
        cv.line((float)(cx + 2), (float)(cy - 7), (float)(cx - 4), (float)cy, col);
        cv.line((float)(cx - 4), (float)cy,       (float)(cx + 1), (float)cy, col);
        cv.line((float)(cx + 1), (float)cy,       (float)(cx - 2), (float)(cy + 7), col);
        cv.line((float)(cx + 3), (float)(cy - 7), (float)(cx - 3), (float)cy, col);
        cv.line((float)(cx + 2), (float)cy,       (float)(cx - 1), (float)(cy + 7), col);
    }
}

void MockupUI::drawThemeCust(Canvas &cv, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    const uint16_t railBg = shade565(c(th.bg), -0.35f);
    const uint16_t activeBg = blend565(42, c(th.acc), c(th.bg));
    const bool isLight = (customTheme_.bg == 0xe6eaee);

    // 1) Left vertical 3-tab rail (x=0..53, y=0..218 above footer)
    if (cv.hit(0, 0, 54, 218)) {
        cv.fillRect(0, 0, 54, 218, railBg);
        cv.fillRect(53, 0, 1, 218, c(th.line));
        static const char *const kCustTabs[3] = { "COLOR", "CARDS", "FX" };
        for (int t = 0; t < 3; t++) {
            int ty = 4 + t * 70;
            bool on = (custTab_ == t);
            if (!cv.hit(0, ty, 54, 68)) continue;
            if (on) {
                cv.fillRect(0, ty + 2, 53, 64, activeBg);
                fillRoundBox(cv, 1, ty + 11, 3, 46, 1, c(th.acc));
            } else if (t > 0) {
                cv.fillRect(10, ty - 1, 34, 1, blend565(45, c(th.line), railBg));
            }
            uint16_t ic = c(on ? th.acc : th.lab);
            drawCustRailIcon(cv, 27, ty + 24, t, ic);
            cv.text(font_small, 27, ty + 49, kCustTabs[t], ic, ALIGN_CENTER);
        }
    }

    // 2) Top Header (x=58..316, y=3..27)
    if (cv.hit(56, 0, 264, 30)) {
        cv.text(font_bold, 60, 19, "CUSTOM THEME", c(th.acc));
        strokeRoundCard(cv, 202, 3, 54, 24, 5, th.panel, th.segMid);
        cv.text(font_small, 229, 19, "DASH", c(th.segMid), ALIGN_CENTER);
        fillRoundBox(cv, 260, 3, 56, 24, 5, c(th.acc));
        cv.text(font_bold, 288, 19, "DONE", c(th.onAcc), ALIGN_CENTER);
    }

    // 3) Persistent Live Mini-Preview (x=58, y=31, w=258, h=46)
    if (cv.hit(58, 31, 258, 46)) {
        strokeRoundCard(cv, 58, 31, 258, 46, 6, customTheme_.bg, th.line);
        const bool isTile = (customTheme_.cardBgs[0] != 0);
        const int lw = (customTheme_.lw > 1) ? 2 : 1;
        for (int m = 0; m < 2; m++) {
            int mx = 66 + m * 124;
            int my = 36;
            int mw = 118, mh = 36;
            uint32_t bgC = isTile ? customTheme_.cardBgs[m] : customTheme_.panel;
            uint32_t lnC = isTile ? 0xffffff : (customTheme_.cardLines[m] ? customTheme_.cardLines[m] : customTheme_.line);
            if (customTheme_.glow && !isLight) {
                uint16_t halo = blend565(65, c(lnC), c(customTheme_.bg));
                fillRoundBox(cv, mx - 2, my - 2, mw + 4, mh + 4, 6, halo);
            }
            fillRoundBox(cv, mx, my, mw, mh, 5, c(lnC));
            fillRoundBox(cv, mx + lw, my + lw, mw - lw * 2, mh - lw * 2, 4, c(bgC));

            uint32_t labC = isTile ? 0xE2E8F0 : customTheme_.lab;
            uint32_t valC = isTile ? 0xFFFFFF : customTheme_.txt;
            uint32_t barC = (m == 0) ? customTheme_.acc : (customTheme_.seg ? customTheme_.seg : customTheme_.acc);
            uint32_t trkC = isTile ? 0x1E293B : customTheme_.track;
            cv.text(font_small, mx + 8, my + 12, (m == 0) ? "RPM" : "BOOST", c(labC));
            if (customTheme_.valOutline) {
                cv.textOutline(font_bold, mx + mw - 8, my + 22, (m == 0) ? "6420" : "1.4",
                               c(valC), c(isLight ? 0xFFFFFF : 0x000000), ALIGN_RIGHT, 1, 255, false);
            } else {
                cv.text(font_bold, mx + mw - 8, my + 22, (m == 0) ? "6420" : "1.4", c(valC), ALIGN_RIGHT);
            }
            fillRoundBox(cv, mx + 8, my + 28, mw - 16, 4, 2, c(trkC));
            fillRoundBox(cv, mx + 8, my + 28, (m == 0) ? 74 : 56, 4, 2, c(barC));
        }
    }

    // 4) Tab Body (y=82..213, fits cleanly above 22px footer)
    if (custTab_ == 0) {
        // Card 1: BASE segmented pill (y=82..122)
        if (cv.hit(58, 82, 258, 40)) {
            strokeRoundCard(cv, 58, 82, 258, 40, 6, th.panel, th.line);
            cv.text(font_small, 66, 106, "BASE", c(th.lab));
            strokeRoundCard(cv, 114, 88, 196, 28, 5, th.bg, th.line);
            static const char *const bNames[4] = { "BLK", "CRB", "NVY", "DAY" };
            static const uint32_t bBgs[4] = { 0x000000, 0x0f0f0f, 0x040910, 0xe6eaee };
            for (int b = 0; b < 4; b++) {
                int bx = 116 + b * 48;
                bool on = (customTheme_.bg == bBgs[b]);
                if (on) fillRoundBox(cv, bx, 90, 46, 24, 4, c(th.acc));
                cv.text(font_small, bx + 23, 106, bNames[b], c(on ? th.onAcc : th.lab), ALIGN_CENTER);
            }
        }
        // Card 2: ACCENT 3x6 swatches (18 colors, y=127..213)
        if (cv.hit(58, 127, 258, 86)) {
            strokeRoundCard(cv, 58, 127, 258, 86, 6, th.panel, th.line);
            cv.text(font_small, 66, 140, "ACCENT COLOR (18)", c(th.lab));
            for (int k = 0; k < 18; k++) {
                int col = k % 6;
                int row = k / 6;
                int sx = 65 + col * 41;
                int sy = 146 + row * 21;
                bool on = (customTheme_.acc == kCustCols[k]);
                if (on) {
                    fillRoundBox(cv, sx - 2, sy - 2, 42, 23, 5, c(th.txt));
                }
                fillRoundBox(cv, sx, sy, 38, 19, 4, c(kCustCols[k]));
                if (on) {
                    cv.fillCircle((float)(sx + 19), (float)(sy + 9.5f), 3.4f, c(0x0A0E14));
                    cv.fillCircle((float)(sx + 19), (float)(sy + 9.5f), 1.8f, c(0xFFFFFF));
                }
            }
        }
    } else if (custTab_ == 1) {
        // Card 1: STYLE OFF | LINE | TILE (y=82..124)
        if (cv.hit(58, 82, 258, 42)) {
            strokeRoundCard(cv, 58, 82, 258, 42, 6, th.panel, th.line);
            cv.text(font_small, 66, 107, "STYLE", c(th.lab));
            strokeRoundCard(cv, 122, 89, 188, 28, 5, th.bg, th.line);
            bool tile = (customTheme_.cardBgs[0] != 0);
            bool line = !tile && (customTheme_.cardLines[0] != 0);
            bool off  = !tile && !line;
            if (off)  fillRoundBox(cv, 124, 91, 60, 24, 4, c(th.acc));
            if (line) fillRoundBox(cv, 186, 91, 60, 24, 4, c(th.acc));
            if (tile) fillRoundBox(cv, 248, 91, 60, 24, 4, c(th.acc));
            cv.text(font_small, 154, 107, "OFF",  c(off  ? th.onAcc : th.lab), ALIGN_CENTER);
            cv.text(font_small, 216, 107, "LINE", c(line ? th.onAcc : th.lab), ALIGN_CENTER);
            cv.text(font_small, 278, 107, "TILE", c(tile ? th.onAcc : th.lab), ALIGN_CENTER);
        }
        // Card 2: C1..C6 big 3x2 buttons (y=130..213)
        if (cv.hit(58, 130, 258, 83)) {
            strokeRoundCard(cv, 58, 130, 258, 83, 6, th.panel, th.line);
            cv.text(font_small, 66, 144, "CARD COLORS C1-C6 (TAP)", c(th.lab));
            bool tile = (customTheme_.cardBgs[0] != 0);
            for (int k = 0; k < 6; k++) {
                int col = k % 3;
                int row = k / 3;
                int bx = 66 + col * 83;
                int by = 150 + row * 31;
                char cb[4]; snprintf(cb, sizeof cb, "C%d", k + 1);
                if (tile) {
                    uint32_t bg = customTheme_.cardBgs[k];
                    strokeRoundCard(cv, bx, by, 78, 28, 5, bg, 0xffffff);
                    cv.textOutline(font_bold, bx + 39, by + 19, cb, c(0xffffff), c(0x000000), ALIGN_CENTER, 1, 255, false);
                } else {
                    uint32_t colC = customTheme_.cardLines[k] ? customTheme_.cardLines[k] : customTheme_.line;
                    fillRoundBox(cv, bx, by, 78, 28, 5, c(colC));
                    fillRoundBox(cv, bx + 2, by + 2, 74, 24, 4, c(th.bg));
                    cv.text(font_bold, bx + 39, by + 19, cb, c(colC), ALIGN_CENTER);
                }
            }
        }
    } else {
        // Card 1: SHIFT LIGHT picker button (y=82..123)
        if (cv.hit(58, 82, 258, 41)) {
            strokeRoundCard(cv, 58, 82, 258, 41, 6, th.panel, th.acc);
            fillRoundBox(cv, 68, 93, 18, 18, 4, c(customTheme_.shiftFill));
            cv.strokeRect(68, 93, 18, 18, c(th.txt), 1);
            cv.text(font_bold, 94, 107, "SHIFT LIGHT", c(th.txt));
            cv.text(font_small, 294, 106, kShiftNames[shiftStyle_ % 6], c(th.acc), ALIGN_RIGHT);
            cv.text(font_bold, 302, 107, ">", c(th.acc));
        }
        // Card 2: GLOW EFFECT toggle (y=128..168)
        if (cv.hit(58, 128, 258, 40)) {
            strokeRoundCard(cv, 58, 128, 258, 40, 6, th.panel, th.line);
            cv.text(font_small, 66, 152, "GLOW EFFECT", c(th.lab));
            cv.text(font_small, 268, 152, customTheme_.glow ? "ON" : "OFF", c(customTheme_.glow ? th.acc : th.lab), ALIGN_RIGHT);
            drawIosToggle(cv, 276, 140, customTheme_.glow, th.acc, th.onAcc, th.track);
        }
        // Card 3: split LINE 2PX + OUTLINE toggles (y=173..213)
        if (cv.hit(58, 173, 258, 40)) {
            strokeRoundCard(cv, 58, 173, 258, 40, 6, th.panel, th.line);
            cv.text(font_small, 66, 197, "LINE 2PX", c(th.lab));
            drawIosToggle(cv, 146, 185, customTheme_.lw > 1, th.acc, th.onAcc, th.track);
            cv.fillRect(188, 183, 1, 20, c(th.line));
            cv.text(font_small, 198, 197, "OUTLINE", c(th.lab));
            drawIosToggle(cv, 276, 185, customTheme_.valOutline, th.acc, th.onAcc, th.track);
        }
    }
}

void MockupUI::drawShiftPreview(Canvas &cv, uint8_t style, int x, int y, int w, int h, int R) {
    const MkTheme &th = T();
    drawBox(cv, x, y, w, h, th.frame, th.frameLine, 1);
    const int ix = x + 2, iy = y + 2, iw = w - 4, ih = h - 4;
    cv.fillRect(ix, iy, iw, ih, c(th.barIn));
    const int maxRpm = rpmScale_;
    const int warnSpan = (maxRpm <= 5000) ? 750 : 1000;
    const int midSpan  = (maxRpm <= 5000) ? 1250 : 1500;
    auto zoneCol = [&](int r) -> uint32_t {
        if (r > shiftRpm_) return 0xff2e2e;
        if (r > shiftRpm_ - warnSpan) return 0xffa800;
        if (r > shiftRpm_ - midSpan) return 0xffe600;
        return 0x00e676;
    };
    bool flash = (R >= shiftRpm_);
    bool blink = ((millis() / 100) % 2) == 0;
    const int cy = iy + ih / 2;

    if (flash) {
        if (style == MK_SHIFT_DOT) {
            for (int i = 0; i < 8; i++) {
                float cx = ix + 5 + i * 16.0f;
                uint32_t col = blink ? ((i >= 2 && i <= 5) ? 0xffffff : th.bad) : th.shiftFill;
                cv.fillCircle(cx, cy, ih / 2 - 2, c(col));
            }
        } else if (style == MK_SHIFT_CTR) {
            uint32_t col = blink ? th.bad : th.shiftFill;
            int sw = (iw - 12) / 8;
            for (int i = 0; i < 4; i++) {
                cv.fillRect(ix + 2 + i * (sw + 1), iy + 1, sw, ih - 2, c(col));
                cv.fillRect(ix + iw - 2 - sw - i * (sw + 1), iy + 1, sw, ih - 2, c(col));
            }
            if (blink) cv.fillRect(x + w / 2 - 8, iy, 16, ih, c(0xffffff));
        } else if (style == MK_SHIFT_CHASE) {
            int pos = (int)(millis() / 90) % 8;
            int cw = (iw - 2) / 8;
            for (int i = 0; i < 8; i++) {
                int dist = (i - pos + 8) % 8;
                uint32_t col = dist == 0 ? 0xffffff : (dist == 1 ? th.bad : th.shiftFill);
                cv.fillRect(ix + 1 + i * cw, iy + 1, cw - 1, ih - 2, c(col));
            }
        } else if (style == MK_SHIFT_COUNT) {
            cv.fillRect(ix, iy, iw, ih, c(blink ? th.bad : th.shiftFill));
            cv.textOutline(font_small, x + w / 2, cy + 3, "SHIFT!", c(blink ? 0xffffff : th.bad), c(0x000000), ALIGN_CENTER);
        } else {
            cv.fillRect(ix, iy, iw, ih, c(blink ? th.bad : th.shiftFill));
        }
    } else {
        if (style == MK_SHIFT_DOT) {
            int lit = clampi((int)lroundf((float)R / maxRpm * 8.0f), 0, 8);
            for (int i = 0; i < 8; i++) {
                int r = (i + 1) * maxRpm / 8;
                float cx = ix + 5 + i * 16.0f;
                cv.fillCircle(cx, cy, ih / 2 - 2, c(i < lit ? zoneCol(r) : th.track));
            }
        } else if (style == MK_SHIFT_CTR) {
            int lit = clampi((int)lroundf((float)R / maxRpm * 4.0f), 0, 4);
            int sw = (iw - 12) / 8;
            for (int i = 0; i < 4; i++) {
                int r = (i + 1) * maxRpm / 4;
                uint16_t col = c(i < lit ? zoneCol(r) : th.track);
                cv.fillRect(ix + 2 + i * (sw + 1), iy + 1, sw, ih - 2, col);
                cv.fillRect(ix + iw - 2 - sw - i * (sw + 1), iy + 1, sw, ih - 2, col);
            }
        } else if (style == MK_SHIFT_SWEEP || style == MK_SHIFT_COUNT) {
            int pw = clampi((int)((float)(iw - 2) * R / maxRpm), 0, iw - 2);
            for (int px = 0; px < pw; px += 3) {
                int r = px * maxRpm / (iw - 2);
                cv.fillRect(ix + 1 + px, iy + 1, 3, ih - 2, c(zoneCol(r)));
            }
            if (style == MK_SHIFT_COUNT) {
                int rem = shiftRpm_ - R; if (rem < 0) rem = 0;
                uint32_t rc = rem > 1500 ? 0x00e676 : rem > 700 ? 0xffe600 : rem > 300 ? 0xffa800 : 0xff2e2e;
                char rs[8]; snprintf(rs, sizeof rs, "%d", (rem + 5) / 10 * 10);
                cv.textOutline(font_small, x + w / 2, cy + 3, rs, c(rc), c(0x000000), ALIGN_CENTER);
            }
        } else if (style == MK_SHIFT_CHASE) {
            int lit = clampi((int)lroundf((float)R / maxRpm * 8.0f), 0, 8);
            int cw = (iw - 2) / 8;
            for (int i = 0; i < 8; i++) {
                int r = (i + 1) * maxRpm / 8;
                cv.fillRect(ix + 1 + i * cw, iy + 1, cw - 1, ih - 2, c(i < lit ? zoneCol(r) : th.track));
            }
        } else {
            int lit = clampi((int)lroundf((float)R / maxRpm * 10.0f), 0, 10);
            int sw = (iw - 2) / 10;
            for (int i = 0; i < lit; i++) {
                int r = (i + 1) * maxRpm / 10;
                cv.fillRect(ix + 1 + i * sw, iy + 1, sw - 1, ih - 2, c(zoneCol(r)));
            }
        }
    }
}

void MockupUI::drawShiftPick(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)nowMs;
    const MkTheme &th = T();
    drawBox(cv, 2, 2, 316, 28, th.panel, th.line, th.lw);
    if (cv.hit(2, 2, 316, 28)) {
        cv.text(font_bold, 8, 20, "SHIFT LIGHT", c(th.acc));
        drawBox(cv, 206, 5, 52, 22, th.panel, th.segMid, 1);
        cv.text(font_bold, 232, 20, "BACK", c(th.segMid), ALIGN_CENTER);
        drawBox(cv, 262, 5, 52, 22, th.panel, th.acc, 1);
        cv.text(font_bold, 288, 20, "DASH", c(th.acc), ALIGN_CENTER);
    }
    static const char *const kDesc[6] = { "20 BLOCKS", "16 DOTS", "CENTER OUT", "GRADIENT", "RUNNING LIGHT", "RPM COUNTDOWN" };
    int R = v.stale ? (int)(rpmScale_ * 0.78f) : v.rpm;
    for (int i = 0; i < 6; i++) {
        int cx = 8 + (i % 2) * 156, cy = 36 + (i / 2) * 56;
        if (!cv.hit(cx, cy, 148, 52)) continue;
        bool on = (shiftStyle_ == i);
        drawBox(cv, cx, cy, 148, 52, th.panel, on ? th.acc : th.line, on ? 2 : 1);
        cv.text(font_bold, cx + 10, cy + 16, kShiftNames[i], c(on ? th.acc : th.txt));
        cv.text(font_small, cx + 10, cy + 27, kDesc[i], c(th.lab));
        if (on) cv.text(font_small, cx + 138, cy + 16, "IN USE", c(th.acc), ALIGN_RIGHT);
        else if (i >= 4) cv.fillRect(cx + 134, cy + 7, 4, 4, c(0x6dff5c));
        drawShiftPreview(cv, (uint8_t)i, cx + 10, cy + 31, 128, 16, R);
    }
    cv.fillRect(8, 202, 304, 1, c(th.track));
    cv.text(font_small, 8, 224, "FLASH", c(th.lab));
    cv.text(font_small, 8, 234, "COLOR", c(th.lab));
    for (int k = 0; k < 6; k++) {
        int x = 100 + k * 36;
        bool on = (customTheme_.shiftFill == kCustShifts[k]);
        cv.fillRect(x, 208, 32, 24, c(kCustShifts[k]));
        cv.strokeRect(x - 1, 207, 34, 26, c(on ? th.txt : th.track), on ? 2 : 1);
    }
}

void MockupUI::drawPicker(Canvas &cv, const MkView &v, uint32_t nowMs) {
    (void)v; (void)nowMs;
    const MkTheme &th = T();
    drawBox(cv, 4, 4, 312, 214, th.panel, th.line, th.lw);
    if (cv.hit(4, 4, 312, 24)) {
        char hdr[24]; snprintf(hdr, sizeof hdr, "CARD %d", pick_ + 1);
        cv.text(font_bold, 12, 20, hdr, c(th.acc));
        drawBox(cv, 148, 6, 56, 18, pickPage_ == 0 ? th.acc : th.bg, pickPage_ == 0 ? th.acc : th.line, 1);
        cv.text(font_small, 176, 19, "STD", c(pickPage_ == 0 ? th.onAcc : th.txt), ALIGN_CENTER);
        drawBox(cv, 208, 6, 68, 18, pickPage_ == 1 ? th.acc : th.bg, pickPage_ == 1 ? th.acc : th.line, 1);
        cv.text(font_small, 242, 19, "HV/DPF", c(pickPage_ == 1 ? th.onAcc : th.txt), ALIGN_CENTER);
        cv.text(font_bold, 306, 20, "X", c(th.bad), ALIGN_RIGHT);
    }
    const int startIdx = (pickPage_ == 0) ? 0 : 16;
    const int endIdx   = (pickPage_ == 0) ? 16 : MKP_COUNT;
    for (int i = startIdx; i < endIdx; i++) {
        int slot = i - startIdx;
        int x = 10 + (slot % 4) * 76, y = 28 + (slot / 4) * 46, w = 72, h = 42;
        if (!cv.hit(x, y, w, h)) continue;
        bool on = (cards_[pick_] == i);
        drawBox(cv, x, y, w, h, on ? th.acc : th.bg, on ? th.acc : th.track, 1);
        cv.text(font_small, x + 4, y + 14, paramName(i), c(on ? th.onAcc : th.txt));
        cv.text(font_small, x + 4, y + 29, paramPid(i), c(on ? th.onAcc : th.lab));
    }
}

void MockupUI::drawAlert(Canvas &cv, const MkView &v, uint32_t nowMs) {
    const bool hasAi = aiAlert_ && ai_.level() != AI_OK;
    const bool hasRegen = v.dpf.regenActive;
    if (v.stale || nowMs < ackUntil_ || (!hasAi && !hasRegen) ||
        page_ != MK_PAGE_DASH || sub_ != MK_SUB_NONE || pick_ >= 0) return;
    const MkTheme &th = T();
    const bool critical = (hasAi && ai_.level() == AI_CRITICAL) || hasRegen;

    if (critical) {
        constexpr int G = 18;
        float pulse = 0.42f + 0.58f * (0.5f + 0.5f * sinf((float)nowMs * 0.0065f));
        uint8_t glowA[G];
        for (int d = 0; d < G; d++) {
            float f = (float)(G - d) / (float)G;
            glowA[d] = (uint8_t)clampi((int)lroundf(215.0f * pulse * f * f), 0, 235);
        }
        uint16_t edgeCol = c(th.bad);
        const int W = uiW();
        const int fy = is480() ? 290 : 218;
        int yStart = (cv.y0 > 0) ? cv.y0 : 0;
        int yEnd = cv.y0 + cv.h;
        if (yEnd > fy) yEnd = fy;
        for (int y = yStart; y < yEnd; y++) {
            int dy = (y < (fy - 1) - y) ? y : ((fy - 1) - y);
            uint16_t *row = cv.px + (y - cv.y0) * cv.w;
            if (dy < G) {
                uint8_t ay = glowA[dy];
                for (int x = 0; x < W; x++) {
                    int dx = (x < (W - 1) - x) ? x : ((W - 1) - x);
                    uint8_t a = ay;
                    if (dx < G) {
                        uint8_t ax = glowA[dx];
                        a = (uint8_t)(ax + ay - ((ax * ay) >> 8));
                    }
                    if (a > 0) row[x] = blend565(a, edgeCol, row[x]);
                }
            } else {
                for (int x = 0; x < G; x++) {
                    uint8_t a = glowA[x];
                    if (a > 0) {
                        row[x] = blend565(a, edgeCol, row[x]);
                        row[(W - 1) - x] = blend565(a, edgeCol, row[(W - 1) - x]);
                    }
                }
            }
        }
    }

    if (cv.hit(12, 188, 296, 25)) {
        bool blink = ((nowMs / (critical ? 280 : 450)) % 2) == 0;
        uint32_t bCol = critical ? th.bad : th.warn;
        drawBox(cv, 12, 188, 296, 25, th.panel, bCol, 2);
        cv.fillCircle(25.0f, 200.5f, 4.0f, c(blink ? bCol : th.panel));
        char msgBuf[36];
        const char *msgPtr = (hasAi && (!hasRegen || ai_.level() == AI_CRITICAL)) ? ai_.message() : "DPF REGEN - DO NOT STOP!";
        if (hasAi && (!hasRegen || ai_.level() == AI_CRITICAL) && fahr_) {
            if (ai_.code() == AI_COOLANT_HIGH) {
                snprintf(msgBuf, sizeof msgBuf, "AI: COOLANT %dF", (int)lroundf(cToF(v.val[MKP_COOL])));
                msgPtr = msgBuf;
            } else if (ai_.code() == AI_OIL_HIGH) {
                snprintf(msgBuf, sizeof msgBuf, "AI: OIL HOT %dF", (int)lroundf(cToF(v.val[MKP_OIL])));
                msgPtr = msgBuf;
            } else if (ai_.code() == AI_HEAT_SURGE) {
                snprintf(msgBuf, sizeof msgBuf, "AI: HEAT RISE %+.1fF", (double)(ai_.heatRatePer10s() * 1.8f));
                msgPtr = msgBuf;
            }
        }
        cv.text(font_bold, 152, 205, msgPtr, c(bCol), ALIGN_CENTER);
        cv.text(font_small, 300, 205, "MUTE", c(th.lab), ALIGN_RIGHT);
    }
}

void MockupUI::finishSwipeIfNeeded() {
    if (swipeAnim_ && swipeTo_ != 0.0f && fabsf(swipeTo_ - swipeX_) < 160.0f) {
        page_ = swipeTargetPage_;
        dtcConfirm_ = false;
        dragClearTapMs_ = 0;
    }
    swipeAnim_ = false;
    swipeActive_ = false;
    swipeX_ = 0.0f;
}

void MockupUI::beginSwipeDrag(int dxPx) {
    finishSwipeIfNeeded();
    swipeActive_ = true;
    swipeAnim_ = false;
    updateSwipeDrag(dxPx);
}

void MockupUI::updateSwipeDrag(int dxPx) {
    swipeX_ = clampf((float)dxPx, -320.0f, 320.0f);
    swipeOtherPage_ = (swipeX_ <= 0.0f)
        ? (uint8_t)((page_ + 1) % MK_PAGE_COUNT)
        : (uint8_t)((page_ + MK_PAGE_COUNT - 1) % MK_PAGE_COUNT);
}

void MockupUI::endSwipeDrag(int dxPx, float velPxPerSec, uint32_t nowMs) {
    updateSwipeDrag(dxPx);
    bool goNext = (dxPx <= -85) || (dxPx <= -24 && velPxPerSec <= -380.0f);
    bool goPrev = (dxPx >= 85)  || (dxPx >= 24  && velPxPerSec >= 380.0f);
    if (goNext) {
        swipeTo_ = -320.0f;
        swipeOtherPage_ = swipeTargetPage_ = (uint8_t)((page_ + 1) % MK_PAGE_COUNT);
        autoMochiActive_ = false;
        lastUserNavMs_ = nowMs;
        idleStopSinceMs_ = 0;
    } else if (goPrev) {
        swipeTo_ = 320.0f;
        swipeOtherPage_ = swipeTargetPage_ = (uint8_t)((page_ + MK_PAGE_COUNT - 1) % MK_PAGE_COUNT);
        autoMochiActive_ = false;
        lastUserNavMs_ = nowMs;
        idleStopSinceMs_ = 0;
    } else {
        swipeTo_ = 0.0f;
        swipeTargetPage_ = page_;
    }
    swipeFrom_ = swipeX_;
    swipeStartMs_ = nowMs;
    swipeActive_ = false;
    swipeAnim_ = true;
    float dist = fabsf(swipeTo_ - swipeFrom_);
    uint32_t dur = (uint32_t)clampi((int)(110.0f + dist * 0.40f), 110, 230);
    if (fabsf(velPxPerSec) > 650.0f && swipeTo_ != 0.0f) {
        dur = (dur * 3) / 4;
        if (dur < 90) dur = 90;
    }
    swipeDurMs_ = dur;
}

void MockupUI::animateToPage(uint8_t targetPage, int dir, uint32_t nowMs) {
    finishSwipeIfNeeded();
    targetPage %= MK_PAGE_COUNT;
    if (targetPage == page_) return;
    swipeActive_ = false;
    swipeAnim_ = true;
    swipeTargetPage_ = swipeOtherPage_ = targetPage;
    swipeFrom_ = 0.0f;
    swipeTo_ = (dir >= 0) ? -320.0f : 320.0f;
    swipeX_ = 0.0f;
    swipeStartMs_ = nowMs;
    swipeDurMs_ = 185;
}

void MockupUI::spawnMochiHearts(int cx, int cy) {
    for (int n = 0; n < 4; n++) {
        int slot = -1;
        float minLife = 99.0f;
        for (int i = 0; i < 6; i++) {
            if (mochiParts_[i].life <= 0.0f) { slot = i; break; }
            if (mochiParts_[i].life < minLife) { minLife = mochiParts_[i].life; slot = i; }
        }
        if (slot < 0) continue;
        MochiPart &p = mochiParts_[slot];
        p.kind = 0;
        p.x = clampf((float)(cx - 50 + (n * 33) + ((millis() + n * 19) % 21) - 10), 28.0f, 292.0f);
        p.y = clampf((float)(cy - 8 + (n % 2) * 14), 56.0f, 165.0f);
        p.vx = (float)(((int)((millis() + n * 31) % 25)) - 12);
        p.vy = -26.0f - (float)(n * 5);
        p.maxLife = 1.7f + (float)n * 0.15f;
        p.life = p.maxLife;
    }
}

void MockupUI::updateMochi(const MkView &v, uint32_t nowMs) {
#if defined(EDITH_MOTO_BUILD)
    (void)v; (void)nowMs;
    return;
#endif
    bool alertNow = aiAlert_ && !v.stale && ai_.level() >= AI_ADVISORY && nowMs >= ackUntil_;

    // 1. Auto Idle-Switch: DASH -> MOCHI when stopped 10s; MOCHI -> DASH on drive or alert
    if (idlePet_ && page_ == MK_PAGE_DASH && sub_ == MK_SUB_NONE && pick_ < 0 && !swiping() && !alertNow) {
        bool isStopped = v.stale || (!simMode_ && v.speed <= 2 && v.rpm < 1800);
        if (isStopped && (nowMs - lastUserNavMs_ >= 15000)) {
            if (idleStopSinceMs_ == 0) idleStopSinceMs_ = nowMs;
            else if (nowMs - idleStopSinceMs_ >= 10000) {
                autoMochiActive_ = true;
                idleStopSinceMs_ = 0;
                animateToPage(MK_PAGE_MOCHI, -1, nowMs);
            }
        } else {
            idleStopSinceMs_ = 0;
        }
    } else if (page_ == MK_PAGE_MOCHI && autoMochiActive_ && !swiping()) {
        if (alertNow || (!v.stale && (v.speed >= 8 || v.rpm >= 2200))) {
            autoMochiActive_ = false;
            idleStopSinceMs_ = 0;
            animateToPage(MK_PAGE_DASH, +1, nowMs);
        }
    }

    // 2. Animation update while Mochi page is visible or swiping in
    bool visible = (page_ == MK_PAGE_MOCHI) || (swiping() && swipeOtherPage_ == MK_PAGE_MOCHI);
    if (!visible) {
        mochiLastMs_ = nowMs;
        return;
    }
    if (mochiLastMs_ == 0) {
        mochiLastMs_ = nowMs;
        mochiNextBlinkMs_ = nowMs + 1800;
    }
    float dt = clampf((float)(nowMs - mochiLastMs_) / 1000.0f, 0.001f, 0.06f);
    mochiLastMs_ = nowMs;

    // Randomized natural blinking (with occasional double-blink)
    if (mochiBlinkPhase_ == 0 && nowMs >= mochiNextBlinkMs_) {
        mochiBlinkPhase_ = 1;
        mochiDoubleBlink_ = ((nowMs / 13) % 5) == 0;
    } else if (mochiBlinkPhase_ == 1) {
        mochiBlinkAmt_ += dt * 12.0f;
        if (mochiBlinkAmt_ >= 1.0f) { mochiBlinkAmt_ = 1.0f; mochiBlinkPhase_ = 2; }
    } else if (mochiBlinkPhase_ == 2) {
        mochiBlinkAmt_ -= dt * 10.0f;
        if (mochiBlinkAmt_ <= 0.0f) {
            mochiBlinkAmt_ = 0.0f;
            if (mochiDoubleBlink_) {
                mochiDoubleBlink_ = false;
                mochiBlinkPhase_ = 1;
            } else {
                mochiBlinkPhase_ = 0;
                mochiNextBlinkMs_ = nowMs + 2400 + (nowMs * 17) % 2400;
            }
        }
    }

    // Smooth eye look interpolation (follows last tap 1.8s, otherwise gentle idle glances)
    float tgtX = 0.0f, tgtY = 0.0f;
    if (nowMs < mochiTouchLookUntil_) {
        tgtX = mochiTargetX_;
        tgtY = mochiTargetY_;
    } else if (!alertNow && nowMs >= mochiPetUntil_) {
        float t = (float)nowMs / 1000.0f;
        tgtX = sinf(t * 0.7f) * 0.45f;
        tgtY = sinf(t * 0.43f) * 0.25f;
    }
    float k = clampf(dt * 10.0f, 0.0f, 1.0f);
    mochiLookX_ += (tgtX - mochiLookX_) * k;
    mochiLookY_ += (tgtY - mochiLookY_) * k;

    // Sleepy 'Z' spawner when R21 ambient is dark
    if (HAS_LDR && ambient_ <= 22 && (!aiAlert_ || ai_.level() < AI_ADVISORY) &&
        nowMs >= mochiPetUntil_ && (nowMs - mochiNextZMs_ >= 1100)) {
        mochiNextZMs_ = nowMs;
        for (int i = 0; i < 6; i++) {
            if (mochiParts_[i].life <= 0.0f) {
                mochiParts_[i].kind = 1;
                mochiParts_[i].x = 228.0f;
                mochiParts_[i].y = 74.0f;
                mochiParts_[i].vx = 12.0f;
                mochiParts_[i].vy = -18.0f;
                mochiParts_[i].maxLife = 1.8f;
                mochiParts_[i].life = 1.8f;
                break;
            }
        }
    }

    // Step particles
    for (int i = 0; i < 6; i++) {
        MochiPart &p = mochiParts_[i];
        if (p.life <= 0.0f) continue;
        p.life -= dt;
        if (p.life <= 0.0f) { p.life = 0.0f; continue; }
        p.x += p.vx * dt;
        p.y += p.vy * dt;
    }
}

#if defined(EDITH_MOTO_BUILD)
static uint8_t  sMotoAfrView = 0;      // 0 = AFR CURVE, 1 = FUEL MAP 6x6
static bool     sMotoShowStft = false; // false = AFR, true = STFT%
static float    sMotoMapAfr[6][6] = {};
static float    sMotoMapStft[6][6] = {};
static uint16_t sMotoMapHit[6][6] = {};
struct MotoTrailPt { uint16_t rpm; uint8_t afr10; };
static MotoTrailPt sMotoTrail[64] = {};
static uint8_t  sMotoTrailHead = 0;
static uint8_t  sMotoTrailCnt = 0;
static uint32_t sMotoSampleMs = 0;
static uint32_t sMotoSimMs = 0;
static float    sMotoSimRpm = 1400.0f;
static float    sMotoSimTps = 12.0f;
static uint8_t  sMotoSimGear = 1;

static void motoAfrReset() {
    memset(sMotoMapAfr, 0, sizeof sMotoMapAfr);
    memset(sMotoMapStft, 0, sizeof sMotoMapStft);
    memset(sMotoMapHit, 0, sizeof sMotoMapHit);
    sMotoTrailHead = 0;
    sMotoTrailCnt = 0;
}

static uint32_t motoAfrColor(float afr) {
    if (afr < 12.2f) return 0x0ea5e9;  // very rich (sky blue)
    if (afr < 13.4f) return 0x10b981;  // power rich (emerald)
    if (afr <= 14.8f) return 0x22c55e; // stoich / ideal (green)
    if (afr <= 15.4f) return 0xf59e0b; // warm / slightly lean (amber)
    return 0xef4444;                   // lean danger (red)
}

static void motoAfrSample(const MkView &v, bool simMode, uint32_t nowMs, float &outRpm, float &outTps, float &outAfr, float &outStft) {
    if (simMode) {
        if (sMotoSimMs == 0) sMotoSimMs = nowMs;
        float dt = (float)(nowMs - sMotoSimMs) * 0.001f;
        if (dt > 0.1f) dt = 0.1f;
        sMotoSimMs = nowMs;

        float phase = fmodf((float)nowMs * 0.001f, 9.0f);
        if (phase < 6.5f) {
            // Pulls through gears 1..5
            float sub = fmodf(phase, 1.3f);
            sMotoSimGear = (uint8_t)(1 + (int)(phase / 1.3f));
            sMotoSimTps = 25.0f + 72.0f * clampf(sub / 0.9f, 0.0f, 1.0f);
            sMotoSimRpm = 2200.0f + 9400.0f * clampf(sub / 1.25f, 0.0f, 1.0f);
        } else {
            // Off-throttle decel / idle
            sMotoSimTps = 4.0f + 6.0f * sinf((float)nowMs * 0.003f);
            sMotoSimRpm = 1450.0f + 400.0f * fabsf(sinf((float)nowMs * 0.002f));
            sMotoSimGear = 1;
        }
        outRpm = sMotoSimRpm;
        outTps = clampf(sMotoSimTps, 0.0f, 100.0f);
        // Realistic tuning AFR curve: lean-ish off-idle, rich WOT top end
        float target = 14.7f - (outTps / 100.0f) * 2.1f + (outRpm > 9500.0f ? -0.45f : 0.0f);
        if (outTps > 55.0f && outRpm > 5000.0f && outRpm < 7500.0f) target += 0.95f; // mid-range lean spot
        outAfr = clampf(target + 0.22f * sinf((float)nowMs * 0.011f), 11.2f, 16.4f);
        outStft = clampf((outAfr - 14.2f) * 3.8f, -12.0f, 12.0f);
    } else {
        outRpm = v.has[MKP_RPM] ? (float)v.rpm : 0.0f;
        outTps = v.has[MKP_THR] ? v.val[MKP_THR] : 0.0f;
        outAfr = v.has[MKP_AFR] ? v.val[MKP_AFR] : 14.7f;
        outStft = v.has[MKP_AFR] ? clampf((outAfr - 14.7f) * 4.0f, -20.0f, 20.0f) : 0.0f;
    }

    if (outRpm >= 800.0f && (nowMs - sMotoSampleMs >= 90u)) {
        sMotoSampleMs = nowMs;
        // Record trail dot
        sMotoTrail[sMotoTrailHead].rpm = (uint16_t)clampf(outRpm, 0.0f, 12000.0f);
        sMotoTrail[sMotoTrailHead].afr10 = (uint8_t)clampf(outAfr * 10.0f, 100.0f, 180.0f);
        sMotoTrailHead = (uint8_t)((sMotoTrailHead + 1) % 64);
        if (sMotoTrailCnt < 64) sMotoTrailCnt++;

        // Record into 6x6 TPS x RPM heatmap (row 0 = 100%, row 5 = 0%)
        int col = (int)clampf((outRpm - 1000.0f) / 1833.0f, 0.0f, 5.0f);
        int row = 5 - (int)clampf(outTps / 16.7f, 0.0f, 5.0f);
        if (sMotoMapHit[row][col] == 0) {
            sMotoMapAfr[row][col] = outAfr;
            sMotoMapStft[row][col] = outStft;
        } else {
            sMotoMapAfr[row][col] = sMotoMapAfr[row][col] * 0.72f + outAfr * 0.28f;
            sMotoMapStft[row][col] = sMotoMapStft[row][col] * 0.72f + outStft * 0.28f;
        }
        if (sMotoMapHit[row][col] < 999) sMotoMapHit[row][col]++;
    }
}
#endif

void MockupUI::drawMochi(Canvas &cv, const MkView &v, uint32_t nowMs) {
    const MkTheme &th = T();
#if defined(EDITH_MOTO_BUILD)
    float rpm = 0.0f, tps = 0.0f, afr = 14.7f, stft = 0.0f;
    motoAfrSample(v, simMode_, nowMs, rpm, tps, afr, stft);

    // Top bar: live chips + CURVE/MAP toggle + RST
    drawBox(cv, 2, 2, 316, 26, th.panel, th.line, 1);
    char b[24];
    snprintf(b, sizeof b, "RPM:%d", (int)rpm);
    cv.text(font_small, 8, 19, b, c(th.txt));
    snprintf(b, sizeof b, "AFR:%.1f", (double)afr);
    cv.text(font_small, 84, 19, b, c(motoAfrColor(afr)));
    snprintf(b, sizeof b, "T:%d%%", (int)tps);
    cv.text(font_small, 148, 19, b, c(th.acc));

    drawBox(cv, 196, 5, 44, 20, sMotoAfrView == 0 ? th.acc : th.bg, sMotoAfrView == 0 ? th.acc : th.line, 1);
    cv.text(font_small, 218, 19, "CURV", c(sMotoAfrView == 0 ? th.onAcc : th.lab), ALIGN_CENTER);
    drawBox(cv, 243, 5, 38, 20, sMotoAfrView == 1 ? th.acc : th.bg, sMotoAfrView == 1 ? th.acc : th.line, 1);
    cv.text(font_small, 262, 19, "MAP", c(sMotoAfrView == 1 ? th.onAcc : th.lab), ALIGN_CENTER);
    drawBox(cv, 284, 5, 30, 20, th.bg, th.warn, 1);
    cv.text(font_small, 299, 19, "RST", c(th.warn), ALIGN_CENTER);

    if (sMotoAfrView == 0) {
        // ---- VIEW 0: AFR CURVE (RPM 0..12k vs AFR 10.0..18.0) ----
        const int gx = 28, gy = 34, gw = 286, gh = 166;
        drawBox(cv, gx, gy, gw, gh, 0x05080d, th.line, 1);

        auto afrY = [&](float a) {
            return gy + (int)((18.0f - clampf(a, 10.0f, 18.0f)) / 8.0f * (float)gh);
        };
        auto rpmX = [&](float r) {
            return gx + (int)(clampf(r, 0.0f, 12000.0f) / 12000.0f * (float)gw);
        };

        // Shaded target zones
        cv.fillRect(gx + 1, gy + 1, gw - 2, afrY(15.2f) - gy - 1, c(0x2d0b0f));                // Lean >15.2
        cv.fillRect(gx + 1, afrY(15.0f), gw - 2, afrY(14.0f) - afrY(15.0f), c(0x0c1e38));      // Stoich 14-15
        cv.fillRect(gx + 1, afrY(13.6f), gw - 2, afrY(12.2f) - afrY(13.6f), c(0x082a20));      // Rich 12.2-13.6

        // Horizontal grid + Y labels
        for (int a = 12; a <= 16; a += 2) {
            int y = afrY((float)a);
            cv.fillRect(gx, y, gw, 1, c(0x1e293b));
            snprintf(b, sizeof b, "%d", a);
            cv.text(font_small, gx - 4, y + 4, b, c(th.lab), ALIGN_RIGHT);
        }
        cv.text(font_small, gx - 4, gy + 9, "18", c(0xef4444), ALIGN_RIGHT);
        cv.text(font_small, gx - 4, gy + gh, "10", c(0x38bdf8), ALIGN_RIGHT);

        // Vertical grid + X labels (2k..12k)
        for (int r = 2; r <= 12; r += 2) {
            int x = rpmX((float)r * 1000.0f);
            cv.fillRect(x, gy, 1, gh, c(0x1e293b));
            snprintf(b, sizeof b, "%dk", r);
            cv.text(font_small, x, gy + gh + 13, b, c(th.lab), ALIGN_CENTER);
        }

        // Zone legend strip
        cv.text(font_small, gx + 4, gy + 12, "LEAN >15.2", c(0xf87171));
        cv.text(font_small, gx + 100, gy + 12, "STOICH 14.7", c(0x60a5fa));
        cv.text(font_small, gx + 204, gy + 12, "RICH 12.8", c(0x34f5c5));

        // Plot scatter trail
        for (uint8_t i = 0; i < sMotoTrailCnt; i++) {
            uint8_t idx = (uint8_t)((sMotoTrailHead + 64 - sMotoTrailCnt + i) % 64);
            float pa = (float)sMotoTrail[idx].afr10 * 0.1f;
            int px = rpmX((float)sMotoTrail[idx].rpm);
            int py = afrY(pa);
            cv.fillRect(px - 1, py - 1, 3, 3, c(motoAfrColor(pa)));
        }

        // Glowing live cursor dot
        int cx = rpmX(rpm), cy = afrY(afr);
        cv.fillCircle((float)cx, (float)cy, 6.0f, c(motoAfrColor(afr)));
        cv.fillCircle((float)cx, (float)cy, 3.0f, c(0xffffff));
    } else {
        // ---- VIEW 1: 6x6 TPS x RPM FUEL HEATMAP ----
        const int gx = 32, gy = 46, cw = 46, ch = 26, gap = 1;
        static const char *const kColLbl[6] = { "2k", "4k", "6k", "8k", "10k", "12k" };
        static const char *const kRowLbl[6] = { "100", "80", "60", "40", "20", "0%" };

        // Col headers + Mode pill
        for (int col = 0; col < 6; col++) {
            cv.text(font_small, gx + col * (cw + gap) + cw / 2, gy - 4, kColLbl[col], c(th.lab), ALIGN_CENTER);
        }
        cv.text(font_small, 2, gy - 4, sMotoShowStft ? "STFT" : "AFR", c(th.warn));

        int activeCol = (int)clampf((rpm - 1000.0f) / 1833.0f, 0.0f, 5.0f);
        int activeRow = 5 - (int)clampf(tps / 16.7f, 0.0f, 5.0f);
        bool pulse = ((nowMs / 180) % 2) == 0;

        for (int row = 0; row < 6; row++) {
            int y = gy + row * (ch + gap);
            cv.text(font_small, gx - 4, y + 17, kRowLbl[row], c(th.lab), ALIGN_RIGHT);
            for (int col = 0; col < 6; col++) {
                int x = gx + col * (cw + gap);
                bool hit = (sMotoMapHit[row][col] > 0);
                uint32_t bg = hit ? motoAfrColor(sMotoMapAfr[row][col]) : 0x0b121c;
                bool act = (row == activeRow && col == activeCol);
                drawBox(cv, x, y, cw, ch, bg, act ? (pulse ? 0xffffff : 0x34f5c5) : 0x1e293b, act ? 2 : 1);
                if (hit) {
                    if (sMotoShowStft) snprintf(b, sizeof b, "%+.0f", (double)sMotoMapStft[row][col]);
                    else snprintf(b, sizeof b, "%.1f", (double)sMotoMapAfr[row][col]);
                    cv.text(font_small, x + cw / 2, y + 17, b, c(0x061018), ALIGN_CENTER);
                } else {
                    cv.text(font_small, x + cw / 2, y + 17, "--", c(0x334155), ALIGN_CENTER);
                }
            }
        }
        // Subtle mosaic veil + PRO badge on LITE/DEMO build (live heatmap keeps running underneath!)
        if (!edithIsProUnlocked()) {
            const int mw = 6 * (cw + gap) - gap;
            const int mh = 6 * (ch + gap) - gap;
            for (int my = gy; my < gy + mh; my += 4) {
                int shift = ((my - gy) / 4) % 2;
                for (int mx = gx + shift * 4; mx < gx + mw; mx += 8) {
                    cv.fillRect(mx, my, 4, 4, c(0x0b121c));
                }
            }
            drawBox(cv, gx + mw / 2 - 66, gy + mh / 2 - 22, 132, 44, 0x0b121c, th.warn, 2);
            cv.text(font_bold, gx + mw / 2, gy + mh / 2 - 3, "PRO", c(th.warn), ALIGN_CENTER);
            cv.text(font_small, gx + mw / 2, gy + mh / 2 + 14, "UNLOCK FUEL MAP", c(th.txt), ALIGN_CENTER);
            cv.text(font_small, 160, 217, "LIVE LOGGING • UPGRADE FOR FULL MAP", c(th.warn), ALIGN_CENTER);
        } else {
            cv.text(font_small, 160, 217, "TAP GRID: AFR/STFT%  •  TPS x RPM", c(th.lab), ALIGN_CENTER);
        }
    }
    return;
#endif
    uint16_t bgC = c(th.bg);
    uint16_t whiteC = c(0xffffff);

    enum MochiMood : uint8_t { MOCHI_IDLE = 0, MOCHI_CRUISE, MOCHI_REDLINE, MOCHI_SLEEPY, MOCHI_PET, MOCHI_ALERT, MOCHI_COLD };
    MochiMood mood = MOCHI_IDLE;
    if (aiAlert_ && !v.stale && ai_.level() >= AI_ADVISORY) mood = MOCHI_ALERT;
    else if (nowMs < mochiPetUntil_) mood = MOCHI_PET;
    else if (HAS_LDR && ambient_ <= 22) mood = MOCHI_SLEEPY;
    else if (!v.stale && v.rpm >= shiftRpm_ - 500) mood = MOCHI_REDLINE;
    else if (!v.stale && warmGuard_) {
        bool wOil = false; float wC = 0.0f;
        if (warmTempState(v, wOil, wC) && wC < (float)(warmTargetC_ - 10)) mood = MOCHI_COLD;
        else if (v.speed >= 40 || v.rpm >= 2000) mood = MOCHI_CRUISE;
    }
    else if (!v.stale && (v.speed >= 40 || v.rpm >= 2000)) mood = MOCHI_CRUISE;

    float sec = (float)nowMs / 1000.0f;
    float bobY = sinf(sec * ((mood == MOCHI_PET) ? 11.0f : 2.3f)) * ((mood == MOCHI_PET) ? 4.5f : 2.5f);
    float vibX = 0.0f;
    if (mood == MOCHI_REDLINE) vibX = (float)(((int)(nowMs * 13) % 5) - 2);
    else if (mood == MOCHI_ALERT) vibX = sinf(sec * 36.0f) * 2.5f;
    else if (mood == MOCHI_COLD) vibX = sinf(sec * 28.0f) * 1.4f;

    int lx = (int)lroundf(mochiLookX_ * 10.0f);
    int ly = (int)lroundf(mochiLookY_ * 6.0f);
    int cx = 160 + (int)lroundf(vibX);
    int cy = 104 + (int)lroundf(bobY);

    uint32_t eyeHex = (mood == MOCHI_ALERT || mood == MOCHI_REDLINE) ? th.bad : ((mood == MOCHI_SLEEPY) ? th.warn : ((mood == MOCHI_COLD) ? 0x38BDF8 : th.acc));
    uint16_t eyeC = c(eyeHex);

    // Horizontal speed streaks at redline
    if (mood == MOCHI_REDLINE) {
        uint16_t streakC = blend565(125, c(th.bad), bgC);
        for (int i = 0; i < 6; i++) {
            int sx = ((i * 59 + (int)(nowMs / 3)) % 320);
            int sy = 24 + (i % 3) * 62;
            if (cv.hit(sx - 26, sy, 28, 2)) cv.fillRect(sx - 26, sy, 26, 2, streakC);
        }
    }

    // Rosy cheeks when happy/petted
    if (mood == MOCHI_PET) {
        uint16_t blushC = blend565(115, rgb565(0xff5da2), bgC);
        fillRoundBox(cv, cx - 102, cy + 18, 32, 16, 8, blushC);
        fillRoundBox(cv, cx + 70,  cy + 18, 32, 16, 8, blushC);
    }

    // Draw Left & Right Eyes
    for (int side = 0; side < 2; side++) {
        bool isRight = (side == 1);
        int ex = cx + (isRight ? 56 : -56);
        int ey = cy - 4;

        if (mood == MOCHI_PET) {
            drawThickArc(cv, (float)ex, (float)(ey + 10), 25.0f, 4.8f, 3.50f, 5.92f, 16, eyeC);
        } else if (mood == MOCHI_SLEEPY) {
            drawThickArc(cv, (float)ex, (float)(ey - 8), 24.0f, 3.5f, 0.35f, 2.79f, 14, eyeC);
        } else if (mood == MOCHI_ALERT) {
            float rad = isRight ? 17.5f : 24.5f;
            int pad = (int)rad + 2;
            if (cv.hit(ex - pad, ey - pad, pad * 2, pad * 2)) {
                cv.fillCircle((float)ex + lx * 0.4f, (float)ey + ly * 0.4f, rad, eyeC);
                cv.fillCircle((float)ex + lx * 0.7f, (float)ey + ly * 0.6f, rad * 0.34f, bgC);
            }
        } else if (mood == MOCHI_CRUISE) {
            int ch = clampi((int)lroundf(32.0f * (1.0f - mochiBlinkAmt_ * 0.85f)), 4, 32);
            int rx = ex - 29 + lx / 2;
            int ry = ey - ch / 2 + ly / 2;
            fillRoundBox(cv, rx, ry, 58, ch, ch >= 24 ? 13 : ch / 2, eyeC);
            if (ch > 14 && cv.hit(rx + 30, ry + 2, 14, 14)) {
                cv.fillCircle((float)(ex + 12) + lx * 0.5f, (float)(ey - 5) + ly * 0.4f, 4.5f, whiteC);
            }
        } else {
            // IDLE or REDLINE big rounded glossy eyes
            int openH = clampi((int)lroundf(60.0f * (1.0f - mochiBlinkAmt_)), 4, 60);
            int rx = ex - 28 + (lx * 6) / 10;
            int ry = ey - openH / 2 + ly / 2;
            int rad = (openH >= 38) ? 19 : openH / 2;
            fillRoundBox(cv, rx, ry, 56, openH, rad, eyeC);

            if (mood == MOCHI_REDLINE && openH > 18) {
                if (cv.hit(ex - 32, ey - 36, 64, 30)) {
                    if (!isRight) cv.fillTriangle((float)(ex - 32), (float)(ey - 36), (float)(ex + 32), (float)(ey - 36), (float)(ex + 32), (float)(ey - 8), bgC);
                    else          cv.fillTriangle((float)(ex - 32), (float)(ey - 36), (float)(ex + 32), (float)(ey - 36), (float)(ex - 32), (float)(ey - 8), bgC);
                }
            } else if (openH > 22 && cv.hit(rx, ry, 56, openH)) {
                cv.fillCircle((float)(ex - 11) + lx * 0.7f, (float)(ey - 13) + ly * 0.5f, 6.2f, whiteC);
                cv.fillCircle((float)(ex + 9)  + lx * 0.7f, (float)(ey + 7)  + ly * 0.5f, 2.8f, whiteC);
            }
        }
    }

    // Panic cyan sweat drop in ALERT
    if (mood == MOCHI_ALERT && cv.hit(cx + 80, cy - 42, 16, 22)) {
        uint16_t swC = c(0x38e8ff);
        cv.fillTriangle((float)(cx + 88), (float)(cy - 40), (float)(cx + 82), (float)(cy - 27), (float)(cx + 94), (float)(cy - 27), swC);
        cv.fillCircle((float)(cx + 88), (float)(cy - 26), 6.0f, swC);
    }

    // Cute animated Mouth
    int my = cy + 44;
    if (mood == MOCHI_PET) {
        if (cv.hit(cx - 14, my - 3, 28, 16)) {
            for (int dy = 0; dy <= 11; dy++) {
                float dx = sqrtf(fmaxf(0.0f, 121.0f - (float)(dy * dy)));
                cv.hspan((float)cx - dx, (float)cx + dx, my - 1 + dy, eyeC);
            }
        }
    } else if (mood == MOCHI_ALERT) {
        drawThickArc(cv, (float)cx, (float)(my + 2), 9.0f, 2.0f, 0.0f, 6.283f, 16, eyeC);
    } else if (mood == MOCHI_SLEEPY) {
        drawThickArc(cv, (float)cx, (float)(my + 3), 4.5f, 1.5f, 0.0f, 6.283f, 10, eyeC);
    } else if (mood == MOCHI_REDLINE) {
        if (cv.hit(cx - 20, my - 4, 40, 14)) {
            for (int t = 0; t <= 1; t++) {
                cv.line((float)(cx - 18), (float)(my + 5 + t), (float)(cx - 6),  (float)(my - 2 + t), eyeC);
                cv.line((float)(cx - 6),  (float)(my - 2 + t), (float)(cx + 6),  (float)(my + 5 + t), eyeC);
                cv.line((float)(cx + 6),  (float)(my + 5 + t), (float)(cx + 18), (float)(my - 2 + t), eyeC);
            }
        }
    } else {
        drawThickArc(cv, (float)(cx - 9), (float)(my - 3), 9.0f, 2.2f, 0.25f, 2.90f, 10, eyeC);
        drawThickArc(cv, (float)(cx + 9), (float)(my - 3), 9.0f, 2.2f, 0.25f, 2.90f, 10, eyeC);
    }

    // Floating Hearts / Sleepy 'Z' particles
    for (int i = 0; i < 6; i++) {
        const MochiPart &p = mochiParts_[i];
        if (p.life <= 0.0f) continue;
        uint8_t alpha = (uint8_t)clampi((int)(clampf(p.life / p.maxLife, 0.0f, 1.0f) * 255.0f), 0, 255);
        if (p.kind == 0) {
            drawPixelHeart(cv, (int)lroundf(p.x), (int)lroundf(p.y), blend565(alpha, rgb565(0xff4fd8), bgC));
        } else {
            cv.text(font_bold, (int)lroundf(p.x), (int)lroundf(p.y), "Z", blend565(alpha, rgb565(th.warn), bgC));
        }
    }

    // Subtle bottom telemetry whisper when no toast occupies y=184..216
    bool bannerBusy = (nowMs < toastUntil_ && toast_[0]);
    if (!bannerBusy && cv.hit(20, 198, 280, 18)) {
        char subTxt[32];
        bool wOil = false; float wC = 0.0f;
        if (v.stale) {
            snprintf(subTxt, sizeof subTxt, autoMochiActive_ ? "IDLE PET  |  TAP" : "TAP TO PET");
        } else if (warmGuard_ && warmTempState(v, wOil, wC) && wC < (float)(warmTargetC_ - 10)) {
            snprintf(subTxt, sizeof subTxt, "WARMING %s %d%s",
                     wOil ? "OIL" : "UP",
                     (int)lroundf(fahr_ ? cToF(wC) : wC),
                     fahr_ ? "F" : "C");
        } else {
            snprintf(subTxt, sizeof subTxt, "%d RPM  |  %d%s  |  %.1fV",
                     v.rpm,
                     (int)lroundf(fahr_ ? cToF(v.val[MKP_COOL]) : v.val[MKP_COOL]),
                     fahr_ ? "F" : "C",
                     (double)v.val[MKP_BATT]);
        }
        cv.text(font_small, 160, 212, subTxt, c(th.lab), ALIGN_CENTER);
    }
}

void MockupUI::drawPage(Canvas &cv, uint8_t pg, const MkView &v, uint32_t nowMs) {
    ScopedScale sc(cv, is480() && pg != MK_PAGE_DASH);
    if (!edithIsProUnlocked() && (pg == MK_PAGE_DRAG || pg == MK_PAGE_MOCHI)) {
        const MkTheme &th = T();
        drawBox(cv, 12, 20, 296, 178, th.panel, th.acc, 2);
        if (cv.hit(12, 20, 296, 178)) {
            drawBox(cv, 102, 34, 116, 22, th.warn, th.warn, 1);
            cv.text(font_bold, 160, 50, "PRO EDITION", c(0x000000), ALIGN_CENTER);
            cv.text(font_bold, 160, 88, pg == MK_PAGE_DRAG ? "0-100 DRAG TIMER" : "MOCHI BUDDY PET", c(th.txt), ALIGN_CENTER);
            cv.text(font_small, 160, 116, pg == MK_PAGE_DRAG ? "GPS-FREE LAUNCH & BEST RUNS" : "REACTIVE PET + IDLE AUTO MODE", c(th.lab), ALIGN_CENTER);
            cv.text(font_small, 160, 146, "UNLOCK ALL 4 MODES + AI TOOLS", c(th.acc), ALIGN_CENTER);
            cv.text(font_small, 160, 172, "E.D.I.T.H. WEB FLASHER (LITE)", c(th.lab), ALIGN_CENTER);
        }
        return;
    }
    switch (pg) {
        case MK_PAGE_DASH:  drawDash(cv, v, nowMs); break;
        case MK_PAGE_DATA:  drawData(cv, v); break;
#if !defined(EDITH_MOTO_BUILD)
        case MK_PAGE_GRAPH: drawGraph(cv, v); break;
#endif
        case MK_PAGE_DRAG:  drawDrag(cv, v, nowMs); break;
        case MK_PAGE_DIAG:  drawDiag(cv, v, nowMs); break;
        case MK_PAGE_SETUP: drawSetup(cv, v, nowMs); break;
        case MK_PAGE_MOCHI: drawMochi(cv, v, nowMs); break;
        default:            drawDash(cv, v, nowMs); break;
    }
}

void MockupUI::draw(Canvas &cv, const MkView &v, uint32_t nowMs) {
    fuelIdleLph_ = v.fuelIsIdleLph;
    if (!bootDone_) {
        if (bootMs_ == 0 && cv.y0 == 0) {
            if (driveUi_ == 0) {
                // Build the heavy ring LUT BEFORE the animation clock starts (it used to run mid-boot and freeze)
#if defined(EDITH_MOTO_BUILD)
                initRingLut(clampi(rpmScale_ / 1000, 10, 14));
#else
                initRingLut(clampi(rpmScale_ / 1000, 5, 8));
#endif
                nowMs = millis();
            }
            bootMs_ = (nowMs > 0) ? nowMs : 1;
        }
        uint32_t bt = (bootMs_ > 0 && nowMs >= bootMs_) ? (nowMs - bootMs_) : 0;
#ifdef EDITH_NUI_VER
        if (bt < 2450) {
#elif defined(EDITH_NK_VER)
        if (bt < 4450) {
#else
        if (bt < 5950) {
#endif
            drawBoot(cv, v, bt);
            return;
        }
        bootDone_ = true;
    }
    if (cv.y0 == 0) {
        bool stoppedNow = (!v.stale && !simMode_ && v.speed == 0);
        if (stoppedNow) {
            if (stoppedSinceMs_ == 0) stoppedSinceMs_ = nowMs;
            else if (autoClrP0420_ && !p0420ClearedTrip_ && (nowMs - stoppedSinceMs_) >= 2000 && v.dtcs) {
                if (lastAutoScanMs_ == 0 || (nowMs - lastAutoScanMs_) >= 20000) {
                    lastAutoScanMs_ = nowMs;
                    dtcScanReq_ = true;
                }
            }
        } else {
            stoppedSinceMs_ = 0;
        }
        lastStopped_ = stoppedNow;
        if (sub_ != MK_SUB_NONE || pick_ >= 0) {
            swipeActive_ = false;
            swipeAnim_ = false;
            swipeX_ = 0.0f;
        } else if (swipeAnim_) {
            uint32_t elapsed = (nowMs >= swipeStartMs_) ? (nowMs - swipeStartMs_) : 0;
            float t = (swipeDurMs_ > 0) ? ((float)elapsed / (float)swipeDurMs_) : 1.0f;
            if (t >= 1.0f) {
                if (swipeTo_ != 0.0f) {
                    page_ = swipeTargetPage_;
                    dtcConfirm_ = false;
                    dragClearTapMs_ = 0;
                }
                swipeAnim_ = false;
                swipeX_ = 0.0f;
            } else {
                float inv = 1.0f - t;
                swipeX_ = swipeFrom_ + (swipeTo_ - swipeFrom_) * (1.0f - inv * inv * inv);
            }
        }
        float battV = (v.rawVolt > 5.0f) ? v.rawVolt : v.val[MKP_BATT];
        ai_.update(v.stale, nowMs, v.rpm, v.speed,
                   v.has[MKP_COOL], v.val[MKP_COOL],
                   v.has[MKP_OIL],  v.val[MKP_OIL],
                   v.has[MKP_BATT], battV,
                   v.has[MKP_THR],  v.val[MKP_THR],
                   v.has[MKP_LOAD], v.val[MKP_LOAD],
                   v.has[MKP_AFR],  v.val[MKP_AFR],
                   alertTemp_, lowVolt_,
                   rpmScale_, v.has[MKP_BOOST], v.val[MKP_BOOST],
                   v.hasFuelLph, v.fuelLph);
        gearLearnStep(v, nowMs);
        if (!v.stale && !simMode_ && ai_.tripDistKm() >= 1.5f &&
            ai_.tripAvgKml() >= 3.0f && ai_.tripAvgKml() <= 40.0f &&
            (lastAvgSaveMs_ == 0 || (nowMs - lastAvgSaveMs_) >= 300000u)) {
            longAvgKml_ = longAvgKml_ * 0.7f + ai_.tripAvgKml() * 0.3f;
            lastAvgSaveMs_ = nowMs;
            Preferences p;
            if (p.begin("mkui", false)) { p.putFloat("avgkml", longAvgKml_); p.end(); }
        }
        float tDist = 0.0f;
        uint8_t tEco = 100;
        int tMaxSpd = 0;
        if (ai_.consumeTripStopSummary(&tDist, &tEco, &tMaxSpd) && nowMs >= toastUntil_) {
            char tb[32];
            snprintf(tb, sizeof tb, "TRIP %.1fKM ECO %u%% MAX %d", (double)tDist, (unsigned)tEco, tMaxSpd);
            toast(tb, nowMs);
        }
        float crankV = 0.0f;
        CrankGrade crankG = CRANK_NONE;
        if (ai_.consumeCrankEvent(&crankV, &crankG)) {
            if (!simMode_) {
                savedCrankVolt_ = crankV;
                Preferences p;
                if (p.begin("mkui", false)) { p.putFloat("crank_v", savedCrankVolt_); p.end(); }
            }
            char tb[32];
            const char *tag = (crankG == CRANK_GOOD) ? "GOOD" : ((crankG == CRANK_WEAK) ? "WEAK" : "BAD");
            snprintf(tb, sizeof tb, "CRANK %.1fV (%s)", (double)crankV, tag);
            toast(tb, nowMs);
        }
        if (page_ == MK_PAGE_DRAG) updateDrag(v, nowMs);
        else if (dragState_ == DRAG_RUNNING) resetDrag();

        svc_.update(!v.stale && !simMode_, nowMs, v.rpm, v.rawSpeedKmh);
        if (nowMs >= toastUntil_ && aiAlert_) {
            char svcMsg[32];
            if (svc_.checkStartupReminder(!v.stale && !simMode_, v.rpm, svcMsg, sizeof svcMsg)) {
                toast(svcMsg, nowMs);
            }
        }
        if (warmGuard_ && !v.stale) {
            bool wOil = false; float wC = 0.0f;
            if (warmTempState(v, wOil, wC)) {
                if (wC < (float)(warmTargetC_ - 10)) {
                    warmSeenCold_ = true;
                    warmNotified_ = false;
                } else if (warmSeenCold_ && !warmNotified_ && wC >= (float)warmTargetC_) {
                    warmNotified_ = true;
                    if (nowMs >= toastUntil_) {
                        char wb[32];
                        snprintf(wb, sizeof wb, "ENGINE WARM (%d%s) READY!",
                                 (int)lroundf(fahr_ ? cToF(wC) : wC),
                                 fahr_ ? "F" : "C");
                        toast(wb, nowMs);
                    }
                }
            }
        }
        updateMochi(v, nowMs);
    }
    pushHistory(v, nowMs);

    if (pendingSub_ != MK_SUB_NONE && (int32_t)(nowMs - pendingSubAtMs_) >= 0) {
        sub_ = pendingSub_;
        pendingSub_ = MK_SUB_NONE;
    }

    if (sub_ != MK_SUB_NONE) {
        ScopedScale sc(cv, is480());
        if (sub_ == MK_SUB_FOCUS) drawFocus(cv, v);
        else if (sub_ == MK_SUB_GEARCAL) drawGearCal(cv, v, nowMs);
        else if (sub_ == MK_SUB_THEMECUST) drawThemeCust(cv, nowMs);
        else if (sub_ == MK_SUB_SERVICE) drawService(cv, nowMs);
        else if (sub_ == MK_SUB_TRIP) drawTripInsights(cv, nowMs);
        else if (sub_ == MK_SUB_HV) drawHvBattery(cv, v, nowMs);
        else if (sub_ == MK_SUB_DPF) drawDpfMonitor(cv, v, nowMs);
        else if (sub_ == MK_SUB_WARMUP) drawWarmup(cv);
        else if (sub_ == MK_SUB_PORTAL) drawPortal(cv, nowMs);
        else if (sub_ == MK_SUB_SHIFTPICK) drawShiftPick(cv, v, nowMs);
    } else {
        int sx = (int)lroundf(swipeX_);
        const int W = uiW();
        const int fy = is480() ? 290 : 218;
        if (!swiping() || sx == 0) {
            drawPage(cv, page_, v, nowMs);
        } else if (cv.y0 < fy) {
            if (sx < 0) {
                int split = W + sx;
                if (split > 0) { cv.setSlideWindow(sx, 0, split); drawPage(cv, page_, v, nowMs); }
                if (split < W) { cv.setSlideWindow(split, split, W); drawPage(cv, swipeOtherPage_, v, nowMs); }
                cv.resetSlideWindow();
                if (split > 0 && split < W) {
                    int dh = (cv.y0 + cv.h > fy) ? (fy - cv.y0) : cv.h;
                    if (dh > 0) cv.fillRect(split, cv.y0, 1, dh, c(T().track));
                }
            } else {
                int split = sx;
                if (split > 0) { cv.setSlideWindow(split - W, 0, split); drawPage(cv, swipeOtherPage_, v, nowMs); }
                if (split < W) { cv.setSlideWindow(split, split, W); drawPage(cv, page_, v, nowMs); }
                cv.resetSlideWindow();
                if (split > 0 && split < W) {
                    int dh = (cv.y0 + cv.h > fy) ? (fy - cv.y0) : cv.h;
                    if (dh > 0) cv.fillRect(split, cv.y0, 1, dh, c(T().track));
                }
            }
        }
    }
    cv.resetSlideWindow();
    if (pick_ >= 0) { ScopedScale sc(cv, is480()); drawPicker(cv, v, nowMs); }
    if (!swiping()) { ScopedScale sc(cv, is480()); drawAlert(cv, v, nowMs); }

    const int ty = is480() ? 256 : 190;
    const int tx = is480() ? 90 : 40;
    const int tw = is480() ? 300 : 240;
    if (nowMs < toastUntil_ && toast_[0] && cv.hit(tx, ty, tw, 24)) {
        const MkTheme &th = T();
        drawBox(cv, tx, ty, tw, 24, th.panel, th.acc, 1);
        cv.text(font_small, uiW() / 2, ty + 16, toast_, c(th.acc), ALIGN_CENTER);
    }
    drawFooter(cv, v, nowMs);
}

bool MockupUI::handleTouch(int x, int y, const MkView &v, uint32_t nowMs) {
    pendingSub_ = MK_SUB_NONE;
    if (!bootDone_) { bootDone_ = true; return true; }

    if (pick_ >= 0) {
        if (is480()) { x = (x * 2) / 3; y = (y * 3) / 4; }
        if ((y < 28 && x >= 282) || y >= 214) { pick_ = -1; return true; }
        if (y < 28 && x >= 146 && x < 206) { pickPage_ = 0; return true; }
        if (y < 28 && x >= 206 && x < 282) { pickPage_ = 1; return true; }
        if (y >= 28 && y < 214) {
            int col = clampi((x - 8) / 76, 0, 3);
            int row = clampi((y - 28) / 46, 0, 3);
            int idx = (pickPage_ == 0) ? (row * 4 + col) : (16 + row * 4 + col);
            int maxIdx = (pickPage_ == 0) ? 16 : MKP_COUNT;
            if (idx >= 0 && idx < maxIdx) {
                cards_[pick_] = (uint8_t)idx;
                Preferences p;
                if (p.begin("mkui", false)) {
                    char k[8]; snprintf(k, sizeof k, "c%d", pick_);
                    p.putUChar(k, (uint8_t)idx);
                    p.end();
                }
                pick_ = -1;
                toast(paramName(idx), nowMs);
                return true;
            }
        }
        pick_ = -1;
        return true;
    }

    if (!v.stale && nowMs >= ackUntil_ && page_ == MK_PAGE_DASH && sub_ == MK_SUB_NONE && pick_ < 0) {
        int ax = is480() ? (x * 2) / 3 : x;
        int ay = is480() ? (y * 3) / 4 : y;
        const bool hasAlert = (aiAlert_ && ai_.level() >= AI_ADVISORY) || v.dpf.regenActive;
        if (hasAlert && inBox(ax, ay, 12, 184, 296, 30)) {
            ackUntil_ = nowMs + 30000;
            toast(v.dpf.regenActive ? "DPF ALERT MUTED 30S" : "AI ALERT MUTED 30S", nowMs);
            return true;
        }
    }

    if (y >= (is480() ? 290 : 224)) {
        if (x >= (is480() ? 330 : 218)) {
            toast("SOURCE: SETUP > SRC", nowMs);
            return true;
        }
        if (sub_ != MK_SUB_NONE) {
            if (sub_ == MK_SUB_SERVICE && svcSel_ >= 0) {
                svcSel_ = -1;
                svcResetTapMs_ = 0;
            } else {
                sub_ = MK_SUB_NONE;
            }
            return true;
        }
        if (x < (is480() ? 84 : 56)) {
            autoMochiActive_ = false;
            lastUserNavMs_ = nowMs;
            idleStopSinceMs_ = 0;
            animateToPage((uint8_t)((page_ + MK_PAGE_COUNT - 1) % MK_PAGE_COUNT), -1, nowMs);
            return true;
        }
        if (x < (is480() ? 154 : 108)) {
            autoMochiActive_ = false;
            lastUserNavMs_ = nowMs;
            idleStopSinceMs_ = 0;
            animateToPage((uint8_t)((page_ + 1) % MK_PAGE_COUNT), +1, nowMs);
            return true;
        }
        int target = is480() ? clampi((x - 163) / 18, 0, MK_PAGE_COUNT - 1) : clampi((x - 112) / 13, 0, MK_PAGE_COUNT - 1);
        if (target != page_) {
            autoMochiActive_ = false;
            lastUserNavMs_ = nowMs;
            idleStopSinceMs_ = 0;
            animateToPage((uint8_t)target, target > page_ ? +1 : -1, nowMs);
        }
        return true;
    }

    if (sub_ != MK_SUB_NONE || page_ != MK_PAGE_DASH) {
        if (is480()) { x = (x * 2) / 3; y = (y * 3) / 4; }
    }
    if (sub_ == MK_SUB_SERVICE) {
        if (svcSel_ < 0 || svcSel_ >= SVC_COUNT) {
            if (y < 34 && x >= 248) { sub_ = MK_SUB_NONE; return true; }
            int row = (y - 34) / 44;
            if (row >= 0 && row < SVC_COUNT && y >= 34 && y < 210) {
                if (x >= 248) {
                    svc_.toggleEnabled(row);
                    char tb[28];
                    snprintf(tb, sizeof tb, "%s: %s", svc_.itemName(row), svc_.item(row).enabled ? "ON" : "OFF");
                    toast(tb, nowMs);
                } else {
                    svcSel_ = (int8_t)row;
                    svcResetTapMs_ = 0;
                }
                return true;
            }
            return false;
        }
        const int idx = svcSel_;
        if (y < 34 && x >= 248) { svcSel_ = -1; svcResetTapMs_ = 0; return true; }
        if (inBox(x, y, 2, 92, 96, 34)) {
            svc_.toggleEnabled(idx);
            toast(svc_.item(idx).enabled ? "ALERT ON" : "ALERT OFF", nowMs);
            return true;
        }
        if (inBox(x, y, 102, 92, 104, 34)) {
            svc_.stepInterval(idx, -1);
            char tb[24]; snprintf(tb, sizeof tb, "INT: %lu KM", (unsigned long)svc_.item(idx).intervalKm);
            toast(tb, nowMs);
            return true;
        }
        if (inBox(x, y, 210, 92, 108, 34)) {
            svc_.stepInterval(idx, +1);
            char tb[24]; snprintf(tb, sizeof tb, "INT: %lu KM", (unsigned long)svc_.item(idx).intervalKm);
            toast(tb, nowMs);
            return true;
        }
        if (y >= 130 && y < 168) {
            static const int kAdjVal[4] = { -500, -100, +100, +500 };
            int b = clampi((x - 2) / 80, 0, 3);
            svc_.adjustUsedKm(idx, kAdjVal[b]);
            char tb[24]; snprintf(tb, sizeof tb, "USED: %lu KM", (unsigned long)svc_.usedKm(idx));
            toast(tb, nowMs);
            return true;
        }
        if (inBox(x, y, 2, 170, 212, 40)) {
            if (svcResetTapMs_ == 0 || (nowMs - svcResetTapMs_) >= 3000) {
                svcResetTapMs_ = nowMs;
                toast("TAP AGAIN TO LOG 0KM", nowMs);
            } else {
                svcResetTapMs_ = 0;
                svc_.markServiced(idx);
                toast("SERVICED LOGGED!", nowMs);
            }
            return true;
        }
        if (inBox(x, y, 218, 170, 100, 40)) {
            svcSel_ = -1;
            svcResetTapMs_ = 0;
            return true;
        }
        return false;
    }

    if (sub_ == MK_SUB_DPF) {
        if (y < 44 && x >= 260) { sub_ = MK_SUB_NONE; return true; }
        return true;
    }

    if (sub_ == MK_SUB_HV) {
        if (y < 44 && x >= 260) { sub_ = MK_SUB_NONE; return true; }
        if (y < 44 && x >= 180 && x < 260) {
            hvProfile_ = (uint8_t)((hvProfile_ + 1) % HV_PROF_COUNT);
            Preferences p;
            if (p.begin("mkui", false)) { p.putUChar("hvprof", hvProfile_); p.end(); }
            static const char *const kMsg[HV_PROF_COUNT] = {
                "HV: AUTO PROBE", "HV: TOYOTA 7E2", "HV: TOYOTA TNGA 747", "HV: PRIUS GEN 2", "HV: HYUNDAI/KIA", "HV: STD OBD"
            };
            toast(kMsg[hvProfile_], nowMs);
            return true;
        }
        return true;
    }

    if (sub_ == MK_SUB_TRIP) {
        if (y < 34 && x >= 246) { sub_ = MK_SUB_NONE; return true; }
        if (y >= 184) {
            if (x < 112) {
                autoGear_ = !autoGear_;
                Preferences p;
                if (p.begin("mkui", false)) { p.putBool("autogr", autoGear_); p.end(); }
                toast(autoGear_ ? "AI AUTO GEAR: ON" : "AI AUTO GEAR: OFF", nowMs);
                return true;
            }
            if (x < 212) {
                cycleTankLiters();
                char tb[20]; snprintf(tb, sizeof tb, "TANK: %d L", tankL_);
                toast(tb, nowMs);
                return true;
            }
            ai_.resetTrip();
            toast("TRIP RESET", nowMs);
            return true;
        }
        return true;
    }

    if (sub_ == MK_SUB_FOCUS) {
        if (y >= 175) { sub_ = MK_SUB_NONE; return true; }
        if (x < 120) focus_ = (focus_ + MKP_COUNT - 1) % MKP_COUNT;
        else focus_ = (focus_ + 1) % MKP_COUNT;
        return true;
    }

    if (sub_ == MK_SUB_GEARCAL) {
        const int perCol = (gears_ > 6) ? 4 : 3;
        const int rowStep = (gears_ > 6) ? 32 : 42;
        const int rowH = (gears_ > 6) ? 30 : 38;
        const int yBase = (gears_ > 6) ? 44 : 46;
        for (int i = 0; i < gears_; i++) {
            int col = i / perCol, bx = 2 + col * 159, by = yBase + (i % perCol) * rowStep;
            if (inBox(x, y, bx + 70, by, 88, rowH)) { setGear(i, v, nowMs); return true; }
        }
        if (inBox(x, y, 2, 170, 104, 54)) {
            int nextG = (gears_ == 5) ? 6 : ((gears_ == 6) ? 7 : 5);
            setGearCount(nextG);
            return true;
        }
        if (inBox(x, y, 108, 170, 104, 54)) {
            static const float kDef[7] = { 7.0f, 12.4f, 18.2f, 24.4f, 30.6f, 36.8f, 43.0f };
            for (int i = 0; i < 7; i++) { ratios_[i] = kDef[i]; learned_[i] = 0; }
            toast("RESET RATIOS", nowMs);
            return true;
        }
        if (inBox(x, y, 214, 170, 106, 54)) { sub_ = MK_SUB_NONE; return true; }
        return false;
    }

    if (sub_ == MK_SUB_PORTAL) {
        if (inBox(x, y, 12, 36, 136, 174)) {
            portalUrlQr_ = !portalUrlQr_;
            toast(portalUrlQr_ ? "QR: OPEN 192.168.4.1" : "QR: JOIN EDITH-SETUP", nowMs);
            return true;
        }
        if (inBox(x, y, 156, 168, 156, 42)) {
            portalRebootReq_ = true;
            toast("REBOOTING...", nowMs);
            return true;
        }
        return true;
    }

    if (sub_ == MK_SUB_WARMUP) {
        if (y < 34 && x >= 250) { sub_ = MK_SUB_NONE; return true; }
        Preferences p;
        if (y >= 36 && y < 86 && x >= 196) {
            warmGuard_ = !warmGuard_;
            if (p.begin("mkui", false)) { p.putBool("warm_on", warmGuard_); p.end(); }
            toast(warmGuard_ ? "WARM-UP GUARD: ON" : "WARM-UP GUARD: OFF", nowMs);
            return true;
        }
        if (y >= 90 && y < 140) {
            if (x >= 158 && x < 200) warmTargetC_ = clampi(warmTargetC_ - 5, 65, 90);
            else if (x >= 268)        warmTargetC_ = clampi(warmTargetC_ + 5, 65, 90);
            else return true;
            if (p.begin("mkui", false)) { p.putInt("warm_c", warmTargetC_); p.end(); }
            return true;
        }
        if (y >= 144 && y < 194) {
            static const int kColdSteps[6] = { 0, 2500, 3000, 3500, 4000, 4500 };
            int idx = 3;
            for (int k = 0; k < 6; k++) if (kColdSteps[k] == coldRevRpm_) idx = k;
            if (x >= 158 && x < 200) idx = (idx + 5) % 6;
            else if (x >= 268)        idx = (idx + 1) % 6;
            else return true;
            coldRevRpm_ = kColdSteps[idx];
            if (p.begin("mkui", false)) { p.putInt("warm_rpm", coldRevRpm_); p.end(); }
            return true;
        }
        return false;
    }

    if (sub_ == MK_SUB_SHIFTPICK) {
        if (y < 34 && x >= 196 && x < 258) { sub_ = MK_SUB_THEMECUST; return true; }
        if (y < 34 && x >= 258) { sub_ = MK_SUB_NONE; page_ = MK_PAGE_DASH; return true; }
        if (y >= 36 && y < 200 && x >= 8 && x < 312) {
            int col = (x - 8) / 156, row = (y - 36) / 56;
            if (col >= 0 && col < 2 && row >= 0 && row < 3) {
                int px = 8 + col * 156, py = 36 + row * 56;
                if (x < px + 148 && y < py + 52) {
                    int idx = row * 2 + col;
                    setShiftStyle((uint8_t)idx);
                    char t[24]; snprintf(t, sizeof t, "SHIFT FX: %s", kShiftNames[idx]);
                    toast(t, nowMs);
                    return true;
                }
            }
        }
        if (y >= 204 && x >= 100 && x < 316) {
            int k = (x - 100) / 36;
            if (k >= 0 && k < 6) {
                customTheme_.shiftFill = kCustShifts[k];
                saveCustomTheme();
                toast("FLASH COLOR SET", nowMs);
                return true;
            }
        }
        return false;
    }

    if (sub_ == MK_SUB_THEMECUST) {
        if (x < 56) {
            custTab_ = (uint8_t)clampi((y - 4) / 70, 0, 2);
            return true;
        }
        if (y < 30 && x >= 200 && x < 258) { sub_ = MK_SUB_NONE; page_ = MK_PAGE_DASH; return true; }
        if (y < 30 && x >= 258) { sub_ = MK_SUB_NONE; return true; }

        if (custTab_ == 0) {
            if (y >= 82 && y < 124 && x >= 112) {
                int b = clampi((x - 114) / 48, 0, 3);
                static const uint32_t bBg[4]  = { 0x000000, 0x0f0f0f, 0x040910, 0xe6eaee };
                static const uint32_t bPn[4]  = { 0x0b0b12, 0x161616, 0x07101a, 0xffffff };
                static const uint32_t bFr[4]  = { 0x12121d, 0x1d1b17, 0x0b1b2a, 0xcdd5dd };
                static const uint32_t bFl[4]  = { 0x2f2f46, 0x3a3a3a, 0x173048, 0x8f9ba7 };
                static const uint32_t bTx[4]  = { 0xffffff, 0xf2f2f2, 0xd2dce2, 0x0a1016 };
                static const uint32_t bLb[4]  = { 0x9ea3b8, 0x8a8a8a, 0x5b7685, 0x5a6875 };
                static const uint32_t bTr[4]  = { 0x1d1d2b, 0x262626, 0x11263a, 0xd7dde3 };
                customTheme_.bg = bBg[b]; customTheme_.panel = bPn[b]; customTheme_.frame = bFr[b];
                customTheme_.frameLine = bFl[b]; customTheme_.barIn = (b == 3) ? 0xf4f6f8 : 0x000000;
                customTheme_.txt = bTx[b]; customTheme_.lab = bLb[b]; customTheme_.track = bTr[b];
                customTheme_.onAcc = (b == 3) ? 0xffffff : 0x080810;
                saveCustomTheme();
                return true;
            }
            if (y >= 144 && y < 212 && x >= 63) {
                int col = clampi((x - 65) / 41, 0, 5);
                int row = clampi((y - 146) / 21, 0, 2);
                int k = row * 6 + col;
                customTheme_.acc = kCustCols[k];
                if (customTheme_.cardLines[0] == 0) customTheme_.line = kCustCols[k];
                saveCustomTheme();
                return true;
            }
        } else if (custTab_ == 1) {
            if (y >= 82 && y < 126 && x >= 120) {
                if (x < 185) {
                    for (int i = 0; i < 6; i++) { customTheme_.cardLines[i] = 0; customTheme_.cardBgs[i] = 0; }
                    customTheme_.line = customTheme_.acc;
                    saveCustomTheme();
                    return true;
                } else if (x < 247) {
                    static const uint32_t kC[6] = { 0xff4fd8, 0x00f0ff, 0xffe600, 0x6dff5c, 0xb47aff, 0xff8533 };
                    for (int i = 0; i < 6; i++) { customTheme_.cardLines[i] = kC[i]; customTheme_.cardBgs[i] = 0; }
                    saveCustomTheme();
                    return true;
                } else {
                    for (int i = 0; i < 6; i++) { customTheme_.cardBgs[i] = kTileCols[i]; customTheme_.cardLines[i] = 0; }
                    customTheme_.valOutline = true;
                    saveCustomTheme();
                    return true;
                }
            }
            if (y >= 148 && y < 214 && x >= 64) {
                int col = clampi((x - 66) / 83, 0, 2);
                int row = (y >= 180) ? 1 : 0;
                int k = row * 3 + col;
                if (customTheme_.cardBgs[0] != 0) {
                    int cur = 0;
                    for (int c = 0; c < 18; c++) if (kTileCols[c] == customTheme_.cardBgs[k]) cur = c;
                    customTheme_.cardBgs[k] = kTileCols[(cur + 1) % 18];
                } else {
                    if (customTheme_.cardLines[0] == 0) {
                        for (int i = 0; i < 6; i++) customTheme_.cardLines[i] = customTheme_.line;
                    }
                    int cur = 0;
                    for (int c = 0; c < 18; c++) if (kCustCols[c] == customTheme_.cardLines[k]) cur = c;
                    customTheme_.cardLines[k] = kCustCols[(cur + 1) % 18];
                }
                saveCustomTheme();
                return true;
            }
        } else {
            if (y >= 82 && y < 125) { sub_ = MK_SUB_SHIFTPICK; return true; }
            if (y >= 126 && y < 170) { customTheme_.glow = !customTheme_.glow; saveCustomTheme(); return true; }
            if (y >= 171 && y < 215) {
                if (x < 188) customTheme_.lw = (customTheme_.lw > 1) ? 1 : 2;
                else         customTheme_.valOutline = !customTheme_.valOutline;
                saveCustomTheme();
                return true;
            }
        }
        return false;
    }

    if (page_ == MK_PAGE_DASH) {
        if (driveUi_ == 2 || driveUi_ == 4 || driveUi_ == 6) {
            return false;
        } else if (driveUi_ == 3) {
            if (y >= 176 && y < 218) {
                int idx = clampi((x - 4) / 79, 0, 3);
                pick_ = idx + 1;
                pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                return true;
            }
            return false;
        } else if (driveUi_ == 7 || driveUi_ == 8) {
            // Tap any of the 4 side cards on GT-7 to swap cards_[1..4]
            if (y >= 18 && y < 198) {
                if (x < 106) {
                    pick_ = (y < 108) ? 1 : 2;
                    pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                    return true;
                } else if (x >= 214) {
                    pick_ = (y < 108) ? 3 : 4;
                    pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                    return true;
                }
            }
            return false;
        } else if (driveUi_ == 5) {
            if (y >= 168 && y < 214) {
                int idx = clampi((x - 10) / 76, 0, 3);
                pick_ = idx + 1;
                pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                return true;
            }
            return false;
        } else if (driveUi_ == 0) {
            if (is480()) {
                if (x >= 252) {
                    if (y >= 80  && y < 144) { pick_ = 1; pickPage_ = (cards_[1] >= 16) ? 1 : 0; return true; }
                    if (y >= 144 && y < 208) { pick_ = 2; pickPage_ = (cards_[2] >= 16) ? 1 : 0; return true; }
                    if (y >= 208 && y < 276) { pick_ = 3; pickPage_ = (cards_[3] >= 16) ? 1 : 0; return true; }
                } else {
                    int dx = x - 152, dy = y - 145;
                    if (dx * dx + dy * dy <= 68 * 68) { pick_ = 0; pickPage_ = (cards_[0] >= 16) ? 1 : 0; return true; }
                }
            } else if (x >= 172) {
                if (y >= 62  && y < 110) { pick_ = 1; pickPage_ = (cards_[1] >= 16) ? 1 : 0; return true; }
                if (y >= 110 && y < 157) { pick_ = 2; pickPage_ = (cards_[2] >= 16) ? 1 : 0; return true; }
                if (y >= 157 && y < 210) { pick_ = 3; pickPage_ = (cards_[3] >= 16) ? 1 : 0; return true; }
            } else {
                int dx = x - 104, dy = y - 109;
                if (dx * dx + dy * dy <= 50 * 50) { pick_ = 0; pickPage_ = (cards_[0] >= 16) ? 1 : 0; return true; }
            }
        } else if (driveUi_ == 9) {
            if (is480()) {
                if (y >= 42 && y < 284) {
                    int col = clampi((x - 4) / 159, 0, 2);
                    int row = (y < 164) ? 0 : 1;
                    pick_ = row * 3 + col;
                    pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                    return true;
                }
            } else if (y >= 32 && y < 216) {
                int col = clampi((x - 3) / 106, 0, 2);
                int row = (y < 125) ? 0 : 1;
                pick_ = row * 3 + col;
                pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
                return true;
            }
            return false;
        } else if (y >= (is480() ? 66 : 48) && y < (is480() ? 252 : 185)) {
            if (is480()) {
                if (x < 163)       { pick_ = 0; }
                else if (x < 321)  { pick_ = (y < 158) ? 1 : 3; }
                else               { pick_ = (y < 158) ? 2 : 4; }
            } else {
                if (x < 108)       { pick_ = 0; }
                else if (x < 215)  { pick_ = (y < 116) ? 1 : 3; }
                else               { pick_ = (y < 116) ? 2 : 4; }
            }
            pickPage_ = (cards_[pick_] >= 16) ? 1 : 0;
            return true;
        }
    } else if (page_ == MK_PAGE_DATA) {
        int col = (x - 2) / 79, row = (y - 2) / 54;
        int idx = row * 4 + col;
#if defined(EDITH_MOTO_BUILD)
        static const int kMotoItems[12] = {
            MKP_RPM, MKP_SPEED, MKP_COOL, MKP_IAT,
            MKP_MAP, MKP_THR,   MKP_BATT, MKP_AFR,
            MKP_TIMING, MKP_LOAD, MKP_FUEL, MKP_GEAR
        };
        if (idx >= 0 && idx < 12) { focus_ = kMotoItems[idx]; sub_ = MK_SUB_FOCUS; return true; }
        if (idx == 12) { animateToPage(MK_PAGE_DIAG, +1, nowMs); return true; }
        if (idx == 13) { animateToPage(MK_PAGE_MOCHI, +1, nowMs); return true; }
        if (idx == 14) { toast("HONDA 4P K-LINE 10.4K", nowMs); return true; }
        if (idx == 15) { animateToPage(MK_PAGE_DRAG, +1, nowMs); return true; }
        return false;
#endif
        if (dataPage_ == 0) {
            static const int kItems[15] = {
                MKP_RPM, MKP_SPEED, MKP_COOL, MKP_OIL,
                MKP_IAT, MKP_AMB, MKP_BATT, MKP_THR,
                MKP_LOAD, MKP_MAP, MKP_BOOST, MKP_MAF,
                MKP_TIMING, MKP_FUEL, MKP_AFR
            };
            if (idx >= 0 && idx < 15) { focus_ = kItems[idx]; sub_ = MK_SUB_FOCUS; return true; }
            if (idx == 15) { dataPage_ = 1; return true; }
        } else {
            static const int kItems2[8] = {
                MKP_HV_SOC, MKP_HV_KW, MKP_HV_DV, MKP_DPF_SOOT,
                MKP_DPF_P, MKP_DPF_TMP, MKP_CACT, MKP_ATF
            };
            if (idx >= 0 && idx < 8) { focus_ = kItems2[idx]; sub_ = MK_SUB_FOCUS; return true; }
            if (idx == 8) {
#if defined(EDITH_MOTO_BUILD)
                animateToPage(MK_PAGE_MOCHI, +1, nowMs);
#else
                sub_ = MK_SUB_HV;
#endif
                return true;
            }
            if (idx == 9) {
#if defined(EDITH_MOTO_BUILD)
                toast("HONDA 4P K-LINE 10.4K", nowMs);
#else
                sub_ = MK_SUB_DPF;
#endif
                return true;
            }
            if (idx == 10) { animateToPage(MK_PAGE_DIAG, +1, nowMs); return true; }
            if (idx == 11) { focus_ = MKP_FUEL_LVL; sub_ = MK_SUB_FOCUS; return true; }
            if (idx == 12) { focus_ = MKP_RANGE; sub_ = MK_SUB_FOCUS; return true; }
            if (idx == 15) { dataPage_ = 0; return true; }
        }
    } else if (page_ == MK_PAGE_DRAG) {
        if (inBox(x, y, 2, 176, 154, 36)) {
            resetDrag();
            dragClearTapMs_ = 0;
            toast("DRAG RESET - STOP TO ARM", nowMs);
            return true;
        }
        if (inBox(x, y, 164, 176, 154, 36)) {
            if (dragClearTapMs_ == 0 || (nowMs - dragClearTapMs_) >= 3000) {
                dragClearTapMs_ = nowMs;
                toast("TAP AGAIN TO CLEAR BEST", nowMs);
            } else {
                dragClearTapMs_ = 0;
                dragBest100Ms_ = 0;
                if (!simMode_ && !mph_) {
                    savedBest100Ms_ = 0;
                    Preferences p;
                    if (p.begin("mkui", false)) { p.remove("best100"); p.end(); }
                }
                toast("BEST TIME CLEARED", nowMs);
            }
            return true;
        }
    } else if (page_ == MK_PAGE_DIAG) {
#if defined(EDITH_MOTO_BUILD)
        if (inBox(x, y, 2, 168, 154, 46)) {
            pressX_ = 2; pressY_ = 168; pressUntilMs_ = nowMs + 160;
            dtcScanReq_ = true; toast("SCANNING DTC...", nowMs);
            return true;
        }
        if (inBox(x, y, 164, 168, 154, 46)) {
            pressX_ = 164; pressY_ = 168; pressUntilMs_ = nowMs + 160;
            if (!edithIsProUnlocked()) {
                toast("PRO ONLY: CLEAR DTC", nowMs);
                return true;
            }
            if (!dtcConfirm_) {
                dtcConfirm_ = true;
                toast("TAP AGAIN TO CLEAR DTC", nowMs);
            } else {
                dtcConfirm_ = false;
                dtcClearReq_ = true; toast("CLEARING DTC...", nowMs);
            }
            return true;
        }
        return false;
#endif
        if (y >= 34 && y <= 104) { sub_ = MK_SUB_TRIP; return true; }
        if (inBox(x, y, 192, 108, 124, 30)) {
            if (!edithIsProUnlocked()) {
                toast("PRO ONLY: AUTO P0420", nowMs);
            } else {
                setAutoClrP0420(!autoClrP0420_);
                toast(autoClrP0420_ ? "AUTO P0420: ON" : "AUTO P0420: OFF", nowMs);
            }
            return true;
        }
        if (inBox(x, y, 192, 138, 126, 28)) {
            pressX_ = 194; pressY_ = 142; pressUntilMs_ = nowMs + 160;
#if defined(EDITH_MOTO_BUILD)
            animateToPage(MK_PAGE_MOCHI, +1, nowMs);
#else
            pendingSub_ = MK_SUB_DPF; pendingSubAtMs_ = nowMs + 95;
#endif
            return true;
        }
        if (inBox(x, y, 0, 166, 79, 52)) {
            pressX_ = 2; pressY_ = 178; pressUntilMs_ = nowMs + 160;
            dtcScanReq_ = true; toast("SCANNING DTC...", nowMs); return true;
        }
        if (inBox(x, y, 79, 166, 80, 52)) {
            pressX_ = 82; pressY_ = 178; pressUntilMs_ = nowMs + 160;
            if (!edithIsProUnlocked()) {
                toast("PRO ONLY: CLEAR DTC", nowMs);
            } else {
                if (!dtcConfirm_) { dtcConfirm_ = true; toast("TAP AGAIN TO CLEAR", nowMs); }
                else { dtcConfirm_ = false; dtcClearReq_ = true; toast("CLEARING DTC...", nowMs); }
            }
            return true;
        }
        if (inBox(x, y, 159, 166, 81, 52)) {
            pressX_ = 162; pressY_ = 178; pressUntilMs_ = nowMs + 160;
#if defined(EDITH_MOTO_BUILD)
            animateToPage(MK_PAGE_MOCHI, +1, nowMs);
#else
            pendingSub_ = MK_SUB_HV; pendingSubAtMs_ = nowMs + 95;
#endif
            return true;
        }
        if (inBox(x, y, 240, 166, 80, 52)) {
            pressX_ = 242; pressY_ = 178; pressUntilMs_ = nowMs + 160;
            svcSel_ = -1;
            svcResetTapMs_ = 0;
            pendingSub_ = MK_SUB_SERVICE; pendingSubAtMs_ = nowMs + 95;
            return true;
        }
    } else if (page_ == MK_PAGE_MOCHI) {
#if defined(EDITH_MOTO_BUILD)
        if (y < 32) {
            if (x >= 282) {
                motoAfrReset();
                toast("AFR LOG CLEARED", nowMs);
            } else if (x >= 241) {
                sMotoAfrView = 1;
            } else if (x >= 194) {
                sMotoAfrView = 0;
            }
            return true;
        }
        if (sMotoAfrView == 1 && y < 224) {
            if (!edithIsProUnlocked()) {
                toast("PRO ONLY: FUEL MAP 6x6", nowMs);
                return true;
            }
            sMotoShowStft = !sMotoShowStft;
            toast(sMotoShowStft ? "MAP: STFT %" : "MAP: AFR", nowMs);
            return true;
        }
        return false;
#endif
        if (y < 224) {
            mochiPetUntil_ = nowMs + 2600;
            mochiTargetX_ = clampf(((float)x / 160.0f) - 1.0f, -1.0f, 1.0f);
            mochiTargetY_ = clampf(((float)y / 110.0f) - 1.0f, -1.0f, 1.0f);
            mochiTouchLookUntil_ = nowMs + 1800;
            spawnMochiHearts(x, y);
            return true;
        }
    } else if (page_ == MK_PAGE_SETUP) {
        if (x < 56) {
            setupTab_ = (uint8_t)clampi((y - 4) / 52, 0, 3);
            return true;
        }
        if (y < 22) return false;
        int row = clampi((y - 24) / 48, 0, 3);

        if (setupTab_ == 0) {
            if (row == 0) {
                if (!edithIsProUnlocked()) {
                    if (x >= 264) { toast("PRO ONLY: THEME EDITOR", nowMs); return true; }
                    if (x >= 110 && x < 140) { setThemeIdx((uint8_t)((theme_ + MK_THEME_COUNT - 1) % MK_THEME_COUNT)); return true; }
                    setThemeIdx((uint8_t)((theme_ + 1) % MK_THEME_COUNT));
                    return true;
                }
                if (x >= 264) { setThemeIdx(MK_THEME_COUNT); sub_ = MK_SUB_THEMECUST; return true; }
                if (x >= 110 && x < 140) { setThemeIdx((uint8_t)((theme_ + MK_THEME_COUNT) % (MK_THEME_COUNT + 1))); return true; }
                setThemeIdx((uint8_t)((theme_ + 1) % (MK_THEME_COUNT + 1)));
                return true;
            } else if (row == 1) {
                static const char *const kDrvToast[10] = {
                    "DRIVE: RING", "DRIVE: CLASSIC", "DRIVE: JDM80S", "DRIVE: OUTRUN",
                    "DRIVE: R34 MFD", "DRIVE: MECHA HUD", "DRIVE: MFD ARC", "DRIVE: GT-7 AMBER",
                    "DRIVE: GT-7 ICE", "DRIVE: CLASSIC V2"
                };
                if (!edithIsProUnlocked()) {
                    if (x >= 110 && x < 264) {
                        setDriveUi((uint8_t)((driveUi_ + 1) % 2));
                        toast(driveUi_ == 0 ? "DRIVE: RING (PRO: ALL UI)" : "DRIVE: CLASSIC (PRO: ALL UI)", nowMs);
                        return true;
                    }
#if defined(EDITH_MOTO_BUILD)
                    if (x >= 264) { toast("PRO ONLY: 12K / 14K SCALE", nowMs); return true; }
#else
                    if (x >= 264) { toast("PRO ONLY: 5K / 8K SCALE", nowMs); return true; }
#endif
                }
                if (x >= 110 && x < 140) {
                    setDriveUi((uint8_t)((driveUi_ + 9) % 10));
                    toast(kDrvToast[driveUi_ % 10], nowMs);
                    return true;
                }
                if (x >= 140 && x < 264) {
                    setDriveUi((uint8_t)((driveUi_ + 1) % 10));
                    toast(kDrvToast[driveUi_ % 10], nowMs);
                    return true;
                }
                if (x >= 264) {
#if defined(EDITH_MOTO_BUILD)
                    int next = (rpmScale_ == 10000) ? 12000 : ((rpmScale_ == 12000) ? 14000 : 10000);
                    setRpmScale(next);
                    toast(next == 10000 ? "SCALE: 10K MOTO" : (next == 12000 ? "SCALE: 12K MOTO" : "SCALE: 14K MOTO"), nowMs);
#else
                    int next = (rpmScale_ == 5000) ? 6000 : ((rpmScale_ == 6000) ? 8000 : 5000);
                    setRpmScale(next);
                    if (next == 5000 && shiftRpm_ >= 5000) setShiftRpm(4200);
                    else if (next == 6000 && shiftRpm_ >= 6000) setShiftRpm(5500);
                    toast(next == 5000 ? "SCALE: 5K (DIESEL)" : (next == 6000 ? "SCALE: 6K RPM" : "SCALE: 8K RPM"), nowMs);
#endif
                    return true;
                }
            } else if (row == 2) {
#if HAS_LDR
                if (x >= 244 && y < 144) {
                    uint8_t next = (autoLight_ + 1) % 3;
                    setAutoLight(next);
                    static const char *const kAutoMsg[3] = {
                        "AUTO LIGHT: OFF", "AUTO BRIGHTNESS", "AUTO BRIGHT + DAY"
                    };
                    toast(kAutoMsg[next], nowMs);
                    return true;
                }
#endif
            } else if (row == 3) {
#if !defined(EDITH_MOTO_BUILD)
                if (!edithIsProUnlocked()) { toast("PRO ONLY: MOCHI BUDDY", nowMs); return true; }
                setIdlePet(!idlePet_);
                toast(idlePet_ ? "IDLE MOCHI: ON" : "IDLE MOCHI: OFF", nowMs);
                return true;
#endif
            }
        } else if (setupTab_ == 1) {
            if (row == 0 && x >= 142) {
                setUnitsMph(x >= 227);
                toast(mph_ ? "SPEED: MPH" : "SPEED: KM/H", nowMs);
                return true;
            } else if (row == 1 && x >= 142) {
                setTempFahr(x >= 227);
                toast(fahr_ ? "TEMP: FAHRENHEIT (F)" : "TEMP: CELSIUS (C)", nowMs);
                return true;
            } else if (row == 2 && x >= 142) {
                setBoostPsi(x >= 227);
                toast(boostPsi_ ? "BOOST: PSI" : "BOOST: BAR", nowMs);
                return true;
            } else if (row == 3 && x >= 142) {
                setEconL100(x >= 227);
                toast(econL100_ ? "ECON: L/100KM" : "ECON: KM/L", nowMs);
                return true;
            }
        } else if (setupTab_ == 2) {
            if (row == 3) {
                if (x < 188) {
                    setAiAlert(!aiAlert_);
                    toast(aiAlert_ ? "AI ALERT: ON" : "AI ALERT: OFF", nowMs);
                    return true;
                } else {
                    sub_ = MK_SUB_WARMUP;
                    return true;
                }
            }
        } else {
            if (row == 0 && x >= 142) {
                if (x < 200) setGearUi(0);
                else if (x < 255) setGearUi(1);
                else setGearUi(2);
                return true;
            } else if (row == 1) {
                if (x >= 62 && x < 176) {
                    bool wantSim = (x >= 119);
                    setSimMode(wantSim);
                    autoSim_ = false;
                    userSimToggle_ = true;
                    toast(wantSim ? "SIM MODE: ON" : "OBD BT MODE", nowMs);
                    return true;
                } else if (x >= 180) {
                    bool wantFlip = (x >= 246);
                    setFlip180(wantFlip);
                    toast(wantFlip ? "FLIP: 180 (LEFT USB)" : "FLIP: 0 (NORMAL)", nowMs);
                    return true;
                }
            } else if (row == 2) {
                if (x < 188) {
                    svcSel_ = -1;
                    svcResetTapMs_ = 0;
                    sub_ = MK_SUB_SERVICE;
                    return true;
                } else {
                    sub_ = MK_SUB_GEARCAL;
                    return true;
                }
            } else if (row == 3) {
#if !defined(TOUCH_CST816)
                if (x >= 188) {
                    touchCalReq_ = true;
                    toast("TOUCH CAL...", nowMs);
                    return true;
                }
#endif
                if (!edithIsProUnlocked()) { toast("PRO ONLY: WIFI PORTAL", nowMs); return true; }
                portalEnterReq_ = true;
                toast("STARTING WIFI PORTAL...", nowMs);
                return true;
            }
        }
    }
    return false;
}

bool MockupUI::handleDrag(int x, int y, bool isStart, bool isEnd) {
    if (is480()) { x = (x * 2) / 3; y = (y * 3) / 4; }
    if (page_ != MK_PAGE_SETUP || sub_ != MK_SUB_NONE || pick_ >= 0) {
        dragSlider_ = -1;
        return false;
    }
    if (isStart) {
        dragSlider_ = -1;
        if (x >= 58 && x <= 316) {
            if (setupTab_ == 0 && y >= 120 && y < 168) {
#if HAS_LDR
                if (!(x >= 244 && y < 144)) dragSlider_ = 0;
#else
                dragSlider_ = 0;
#endif
            } else if (setupTab_ == 2) {
                if (y >= 24 && y < 72) dragSlider_ = 1;
                else if (y >= 72 && y < 120) dragSlider_ = 2;
                else if (y >= 120 && y < 168) dragSlider_ = 3;
            }
        }
    }
    if (dragSlider_ < 0) return false;

    float pct = clampf((float)(x - 66) / 242.0f, 0.0f, 1.0f);
    if (dragSlider_ == 0) {
        if (isStart && autoLight_ != 0) setAutoLight(0);
        int val = clampi((int)lroundf(10.0f + pct * 90.0f), 10, 100);
        if (isEnd) setBrightness(val);
        else brightness_ = val;
    } else if (dragSlider_ == 1) {
#if defined(EDITH_MOTO_BUILD)
        int val = clampi((int)lroundf((3000.0f + pct * 11000.0f) / 200.0f) * 200, 3000, 14000);
#else
        int val = clampi((int)lroundf((2000.0f + pct * 5500.0f) / 100.0f) * 100, 2000, 7500);
#endif
        if (isEnd) setShiftRpm(val);
        else shiftRpm_ = val;
    } else if (dragSlider_ == 2) {
        int val = clampi((int)lroundf(95.0f + pct * 35.0f), 95, 130);
        if (isEnd) setAlertTemp(val);
        else alertTemp_ = val;
    } else if (dragSlider_ == 3) {
        float val = roundf((10.8f + pct * 2.0f) * 10.0f) / 10.0f;
        val = clampf(val, 10.8f, 12.8f);
        if (isEnd) setLowVolt(val);
        else lowVolt_ = val;
    }
    if (isEnd) dragSlider_ = -1;
    return true;
}
