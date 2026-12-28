// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Small off-screen RGB565 canvas used to compose one screen region at a time:
// background art -> fills -> anti-aliased text, then pushed to the panel in one go.
// Pure C++ (no Arduino / TFT_eSPI) so the same drawing code runs in the host preview.
#include <stdint.h>
#include "ui/font.h"

static inline uint16_t rgb565(uint32_t rgb888) {
    return (uint16_t)(((rgb888 >> 8) & 0xF800) | ((rgb888 >> 5) & 0x07E0) | ((rgb888 >> 3) & 0x001F));
}

// a = 0 -> bg, a = 255 -> fg
uint16_t blend565(uint8_t a, uint16_t fg, uint16_t bg);
// f > 0 brightens toward white, f < 0 darkens toward black (-1..1)
uint16_t shade565(uint16_t c, float f);

enum TextAlign : uint8_t { ALIGN_LEFT, ALIGN_RIGHT, ALIGN_CENTER };

class Canvas {
public:
    // Region of the 320x240 screen this canvas currently represents.
    int x0 = 0, y0 = 0, w = 0, h = 0;
    int clipX0 = 0, clipX1 = 0;
    uint16_t *px = nullptr;   // w*h pixels, plain RGB565 (not byte-swapped)

    // Attach to a caller-owned buffer of at least cap pixels.
    Canvas(uint16_t *buf, int cap) : px(buf), cap_(cap) {}

    void setSlideWindow(int scrollX, int screenClipL, int screenClipR) {
        x0 = -scrollX;
        clipX0 = screenClipL < 0 ? 0 : (screenClipL > w ? w : screenClipL);
        clipX1 = screenClipR < clipX0 ? clipX0 : (screenClipR > w ? w : screenClipR);
    }
    void resetSlideWindow() {
        x0 = 0;
        clipX0 = 0;
        clipX1 = w;
    }

    // Start composing screen rect (x,y,w,h), pre-filled from the full-screen
    // background image. Returns false if the rect does not fit the buffer.
    bool begin(int x, int y, int rw, int rh, const uint16_t *background320x240);
    // Same, but pre-filled with a solid color — no background image needed
    // (strip rendering: each strip knows its own y range).
    bool begin(int x, int y, int rw, int rh, uint16_t solid);

    // All drawing below takes SCREEN coordinates and clips to the region.
    void pixel(int x, int y, uint16_t c);
    void blendPixel(int x, int y, uint16_t c, uint8_t alpha);
    void fillRect(int x, int y, int rw, int rh, uint16_t c);
    void blendRect(int x, int y, int rw, int rh, uint16_t c, uint8_t alpha);
    void hspan(float xa, float xb, int y, uint16_t c);        // AA ends, for slanted shapes
    void fillCircle(float cx, float cy, float r, uint16_t c); // AA edge
    // Outline of a rectangle, drawn inside the given box (like ctx.strokeRect).
    void strokeRect(int x, int y, int rw, int rh, uint16_t c, int lw = 1);
    // A straight line, anti-aliased on both edges (Bresenham core + AA ends).
    void line(float x0, float y0, float x1, float y1, uint16_t c);
    // Filled triangle (used for the shift arrows and the warning icons).
    void fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c);

    // Text. y is the BASELINE. tabular=true gives every digit the width of the
    // widest digit so numbers don't jitter horizontally as they change.
    int  textWidth(const GaugeFont &f, const char *s, int tracking = 0, bool tabular = false) const;
    int  text(const GaugeFont &f, int x, int y, const char *s, uint16_t c,
              TextAlign align = ALIGN_LEFT, int tracking = 0, bool tabular = false);
    // Crisp morphological dilated outline + core text in one pass (avoids 8-way AA fringe blur on 320x240).
    int  textOutline(const GaugeFont &f, int x, int y, const char *s, uint16_t fg, uint16_t outCol,
                     TextAlign align = ALIGN_LEFT, int rad = 1, uint8_t haloAlpha = 255, bool tabular = false);

    int cap() const { return cap_; }

    // Does a widget's own box put any ink inside the region being composed? Canvas clips
    // every call already, but the calls themselves cost ~5.5 ms per region (measured with
    // the bootrect bench: cost per band is flat whether the band is 4kpx or 9kpx), so the
    // saving comes from not issuing them. Boxes must be the widget's real extent, not the
    // push rect — a box that lies about its ink drops pixels from the panel.
    // The dashrect bench sets skipBbox=false to compose the same rect both ways and compare
    // the pixels, which is how a lying box gets caught without a camera on the panel.
    bool skipBbox = true;
    bool scale320to480 = false;
    bool hit(int x, int y, int rw, int rh) const {
        if (!skipBbox) return true;
        if (scale320to480) {
            int x1 = ((x + rw) * 3) / 2;
            int y1 = ((y + rh) * 4) / 3;
            x = (x * 3) / 2;
            y = (y * 4) / 3;
            rw = x1 - x;
            rh = y1 - y;
        }
        return x < x0 + clipX1 && x + rw > x0 + clipX0 && y < y0 + h && y + rh > y0;
    }

private:
    int cap_;
    void rawPixel(int x, int y, uint16_t c);
    void rawBlendPixel(int x, int y, uint16_t c, uint8_t alpha);
};
