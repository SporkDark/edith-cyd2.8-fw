// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "ui/canvas.h"
#include <math.h>
#include <string.h>

uint16_t blend565(uint8_t a, uint16_t fg, uint16_t bg) {
    if (a == 255) return fg;
    if (a == 0) return bg;
    // Same trick as TFT_eSPI::alphaBlend: spread to 0x07E0F81F so R, G, B mix in one multiply.
    uint32_t a5 = (a + 4) >> 3;
    uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81F;
    uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81F;
    uint32_t r = ((((f - b) * a5) >> 5) + b) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

uint16_t shade565(uint16_t c, float f) {
    if (f > 0) return blend565((uint8_t)(f * 255), 0xFFFF, c);
    if (f < 0) return blend565((uint8_t)(-f * 255), 0x0000, c);
    return c;
}

bool Canvas::begin(int x, int y, int rw, int rh, const uint16_t *bg) {
    if (rw <= 0 || rh <= 0 || rw * rh > cap_) return false;
    x0 = x; y0 = y; w = rw; h = rh;
    clipX0 = 0; clipX1 = rw;
    for (int r = 0; r < rh; r++) {
        if (bg) memcpy(px + r * rw, bg + (y + r) * 320 + x, rw * sizeof(uint16_t));
        else for (int q = 0; q < rw; q++) px[r * rw + q] = rgb565(0x080a0d);
    }
    return true;
}

bool Canvas::begin(int x, int y, int rw, int rh, uint16_t solid) {
    if (rw <= 0 || rh <= 0 || rw * rh > cap_) return false;
    x0 = x; y0 = y; w = rw; h = rh;
    clipX0 = 0; clipX1 = rw;
    for (int i = 0; i < rw * rh; i++) px[i] = solid;
    return true;
}

void Canvas::rawPixel(int x, int y, uint16_t c) {
    x -= x0; y -= y0;
    if (x >= clipX0 && x < clipX1 && (unsigned)y < (unsigned)h) px[y * w + x] = c;
}

void Canvas::rawBlendPixel(int x, int y, uint16_t c, uint8_t a) {
    x -= x0; y -= y0;
    if (x >= clipX0 && x < clipX1 && (unsigned)y < (unsigned)h) {
        uint16_t &d = px[y * w + x];
        d = blend565(a, c, d);
    }
}

void Canvas::pixel(int x, int y, uint16_t c) {
    if (scale320to480) {
        int x1 = ((x + 1) * 3) / 2, y1 = ((y + 1) * 4) / 3;
        x = (x * 3) / 2; y = (y * 4) / 3;
        for (int r = y; r < y1; r++)
            for (int q = x; q < x1; q++) rawPixel(q, r, c);
        return;
    }
    rawPixel(x, y, c);
}

void Canvas::blendPixel(int x, int y, uint16_t c, uint8_t a) {
    if (scale320to480) {
        int x1 = ((x + 1) * 3) / 2, y1 = ((y + 1) * 4) / 3;
        x = (x * 3) / 2; y = (y * 4) / 3;
        for (int r = y; r < y1; r++)
            for (int q = x; q < x1; q++) rawBlendPixel(q, r, c, a);
        return;
    }
    rawBlendPixel(x, y, c, a);
}

void Canvas::fillRect(int x, int y, int rw, int rh, uint16_t c) {
    if (scale320to480) {
        int x1 = ((x + rw) * 3) / 2;
        int y1 = ((y + rh) * 4) / 3;
        x = (x * 3) / 2;
        y = (y * 4) / 3;
        rw = x1 - x;
        rh = y1 - y;
    }
    int xa = x - x0, ya = y - y0, xb = xa + rw, yb = ya + rh;
    if (xa < clipX0) xa = clipX0;
    if (ya < 0) ya = 0;
    if (xb > clipX1) xb = clipX1;
    if (yb > h) yb = h;
    for (int r = ya; r < yb; r++)
        for (int q = xa; q < xb; q++) px[r * w + q] = c;
}

void Canvas::blendRect(int x, int y, int rw, int rh, uint16_t c, uint8_t a) {
    if (scale320to480) {
        int x1 = ((x + rw) * 3) / 2;
        int y1 = ((y + rh) * 4) / 3;
        x = (x * 3) / 2;
        y = (y * 4) / 3;
        rw = x1 - x;
        rh = y1 - y;
    }
    for (int r = y; r < y + rh; r++)
        for (int q = x; q < x + rw; q++) rawBlendPixel(q, r, c, a);
}

void Canvas::hspan(float xa, float xb, int y, uint16_t c) {
    if (xb <= xa) return;
    if (scale320to480) {
        xa *= 1.5f; xb *= 1.5f;
        int ya = (y * 4) / 3, yb = ((y + 1) * 4) / 3;
        for (int yy = ya; yy < yb; yy++) {
            if ((unsigned)(yy - y0) >= (unsigned)h || xb < x0 + clipX0 || xa >= x0 + clipX1) continue;
            int ia = (int)floorf(xa), ib = (int)floorf(xb);
            if (ia == ib) { rawBlendPixel(ia, yy, c, (uint8_t)((xb - xa) * 255)); continue; }
            rawBlendPixel(ia, yy, c, (uint8_t)((1.0f - (xa - ia)) * 255));
            int lo = ia + 1 > x0 + clipX0 ? ia + 1 : x0 + clipX0;
            int hi = ib < x0 + clipX1 ? ib : x0 + clipX1;
            uint16_t *row = px + (yy - y0) * w - x0;
            for (int x = lo; x < hi; x++) row[x] = c;
            float tail = xb - ib;
            if (tail > 0.004f) rawBlendPixel(ib, yy, c, (uint8_t)(tail * 255));
        }
        return;
    }
    // cheap reject: off this canvas's rows or columns (common when composing a narrow strip)
    if ((unsigned)(y - y0) >= (unsigned)h || xb < x0 + clipX0 || xa >= x0 + clipX1) return;
    int ia = (int)floorf(xa), ib = (int)floorf(xb);
    if (ia == ib) { rawBlendPixel(ia, y, c, (uint8_t)((xb - xa) * 255)); return; }
    rawBlendPixel(ia, y, c, (uint8_t)((1.0f - (xa - ia)) * 255));
    int lo = ia + 1 > x0 + clipX0 ? ia + 1 : x0 + clipX0;
    int hi = ib < x0 + clipX1 ? ib : x0 + clipX1;
    uint16_t *row = px + (y - y0) * w - x0;
    for (int x = lo; x < hi; x++) row[x] = c;            // solid middle: direct row writes
    float tail = xb - ib;
    if (tail > 0.004f) rawBlendPixel(ib, y, c, (uint8_t)(tail * 255));
}

void Canvas::fillCircle(float cx, float cy, float r, uint16_t c) {
    if (scale320to480) { cx *= 1.5f; cy *= (4.0f / 3.0f); r *= (4.0f / 3.0f); }
    int yLo = (int)floorf(cy - r - 1); if (yLo < y0) yLo = y0;
    int yHi = (int)ceilf(cy + r + 1);  if (yHi >= y0 + h) yHi = y0 + h - 1;
    int xLo = (int)floorf(cx - r - 1); if (xLo < x0 + clipX0) xLo = x0 + clipX0;
    int xHi = (int)ceilf(cx + r + 1);  if (xHi >= x0 + clipX1) xHi = x0 + clipX1 - 1;
    for (int y = yLo; y <= yHi; y++)
        for (int x = xLo; x <= xHi; x++) {
            float d = sqrtf((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
            float cov = r + 0.5f - d;
            if (cov >= 1) rawPixel(x, y, c);
            else if (cov > 0) rawBlendPixel(x, y, c, (uint8_t)(cov * 255));
        }
}

void Canvas::strokeRect(int x, int y, int rw, int rh, uint16_t c, int lw) {
    if (scale320to480) {
        int x1 = ((x + rw) * 3) / 2;
        int y1 = ((y + rh) * 4) / 3;
        x = (x * 3) / 2;
        y = (y * 4) / 3;
        rw = x1 - x;
        rh = y1 - y;
    }
    if (lw < 1) lw = 1;
    if (lw > rw / 2) lw = rw / 2;
    if (lw > rh / 2) lw = rh / 2;
    if (lw < 1) return;
    for (int t = 0; t < lw; t++) {
        // top and bottom
        for (int q = x + t; q < x + rw - t; q++) {
            rawPixel(q, y + t, c);
            rawPixel(q, y + rh - 1 - t, c);
        }
        // left and right
        for (int r = y + t; r < y + rh - t; r++) {
            rawPixel(x + t, r, c);
            rawPixel(x + rw - 1 - t, r, c);
        }
    }
}

void Canvas::line(float x0, float y0, float x1, float y1, uint16_t c) {
    if (scale320to480) { x0 *= 1.5f; y0 *= (4.0f / 3.0f); x1 *= 1.5f; y1 *= (4.0f / 3.0f); }
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.5f) { rawPixel((int)x0, (int)y0, c); return; }
    // Walk the major axis and blend the two ends, so a diagonal does not look like a staircase.
    int steps = (int)(len * 2.0f) + 1;
    float sx = dx / steps, sy = dy / steps;
    float px = x0, py = y0;
    for (int i = 0; i <= steps; i++) {
        // sub-pixel coverage along the perpendicular of the step
        float fx = px - floorf(px), fy = py - floorf(py);
        rawBlendPixel((int)floorf(px), (int)floorf(py), c, (uint8_t)((1 - fx) * (1 - fy) * 255));
        rawBlendPixel((int)floorf(px) + 1, (int)floorf(py), c, (uint8_t)(fx * (1 - fy) * 255));
        rawBlendPixel((int)floorf(px), (int)floorf(py) + 1, c, (uint8_t)((1 - fx) * fy * 255));
        rawBlendPixel((int)floorf(px) + 1, (int)floorf(py) + 1, c, (uint8_t)(fx * fy * 255));
        px += sx; py += sy;
    }
}

void Canvas::fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
    if (scale320to480) {
        x0 *= 1.5f; y0 *= (4.0f / 3.0f);
        x1 *= 1.5f; y1 *= (4.0f / 3.0f);
        x2 *= 1.5f; y2 *= (4.0f / 3.0f);
    }
    float minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    float maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    int yStart = (int)floorf(minY), yEnd = (int)ceilf(maxY);
    auto edge = [](float ax, float ay, float bx, float by, float px, float py) {
        return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
    };
    for (int py = yStart; py <= yEnd; py++) {
        float fy = py + 0.5f;
        // find the x span covered at this scanline
        float xs[3]; int n = 0;
        const float vx[3] = {x0, x1, x2}, vy[3] = {y0, y1, y2};
        for (int i = 0; i < 3; i++) {
            int j = (i + 1) % 3;
            float ay = vy[i], by = vy[j], ax = vx[i], bx = vx[j];
            if ((ay <= fy && by > fy) || (by <= fy && ay > fy)) {
                float t = (fy - ay) / (by - ay);
                xs[n++] = ax + t * (bx - ax);
            }
        }
        if (n < 2) continue;
        float xa = xs[0] < xs[1] ? xs[0] : xs[1];
        float xb = xs[0] < xs[1] ? xs[1] : xs[0];
        if (xb <= xa) continue;
        int x0i = (int)floorf(xa), x1i = (int)floorf(xb);
        auto clampA = [](float v) -> uint8_t { return (uint8_t)(v <= 0.0f ? 0 : (v >= 255.0f ? 255 : v)); };
        if (x0i == x1i) {
            rawBlendPixel(x0i, py, c, clampA((xb - xa) * 255.0f));
        } else {
            float covL = (x0i + 1.0f) - xa;
            float covR = xb - x1i;
            if (covL > 0.0f) rawBlendPixel(x0i, py, c, clampA(covL * 255.0f));
            for (int px = x0i + 1; px < x1i; px++) rawBlendPixel(px, py, c, 255);
            if (covR > 0.0f) rawBlendPixel(x1i, py, c, clampA(covR * 255.0f));
        }
    }
}

// ---- text ----------------------------------------------------------------

static const GaugeGlyph *findGlyph(const GaugeFont &f, uint16_t code) {
    int lo = 0, hi = f.count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint16_t c = f.glyphs[mid].code;
        if (c == code) return &f.glyphs[mid];
        if (c < code) lo = mid + 1; else hi = mid - 1;
    }
    return nullptr;
}

// Minimal UTF-8 decoder (1-3 byte sequences are all this UI ever uses).
static uint16_t nextCode(const char *&s) {
    uint8_t c = (uint8_t)*s++;
    if (c < 0x80) return c;
    if ((c & 0xE0) == 0xC0 && *s) return (uint16_t)(((c & 0x1F) << 6) | ((uint8_t)*s++ & 0x3F));
    if ((c & 0xF0) == 0xE0 && s[0] && s[1]) {
        uint16_t u = (uint16_t)(((c & 0x0F) << 12) | (((uint8_t)s[0] & 0x3F) << 6) | ((uint8_t)s[1] & 0x3F));
        s += 2;
        return u;
    }
    return '?';
}

static int digitCell(const GaugeFont &f) {
    int m = 0;
    for (char d = '0'; d <= '9'; d++) {
        const GaugeGlyph *g = findGlyph(f, d);
        if (g && g->adv > m) m = g->adv;
    }
    return m;
}

static inline bool isDigit(uint16_t c) { return c >= '0' && c <= '9'; }

int Canvas::textWidth(const GaugeFont &f, const char *s, int tracking, bool tabular) const {
    int cell = tabular ? digitCell(f) : 0, wsum = 0, n = 0;
    while (*s) {
        uint16_t code = nextCode(s);
        const GaugeGlyph *g = findGlyph(f, code);
        int adv = g ? g->adv : f.ascent / 3;
        if (tabular && isDigit(code)) adv = cell;
        wsum += adv + tracking;
        n++;
    }
    return n ? wsum - tracking : 0;
}

int Canvas::text(const GaugeFont &f, int x, int y, const char *s, uint16_t c,
                 TextAlign align, int tracking, bool tabular) {
    if (scale320to480) { x = (x * 3) / 2; y = (y * 4) / 3; }
    int tw = textWidth(f, s, tracking, tabular);
    if (align == ALIGN_RIGHT) x -= tw;
    else if (align == ALIGN_CENTER) x -= tw / 2;
    int cell = tabular ? digitCell(f) : 0;

    while (*s) {
        uint16_t code = nextCode(s);
        const GaugeGlyph *g = findGlyph(f, code);
        if (!g) { x += f.ascent / 3 + tracking; continue; }
        int adv = g->adv, ox = 0;
        if (tabular && isDigit(code)) { ox = (cell - g->adv) / 2; adv = cell; }

        int gx = x + ox + g->dx, gy = y - g->dy;
        if (gx + g->w <= x0 + clipX0 || gx >= x0 + clipX1 || gy + g->h <= y0 || gy >= y0 + h) {
            x += adv + tracking;                              // glyph entirely outside this canvas
            continue;
        }
        const uint8_t *bm = f.bitmap + g->offset;
        for (int r = 0; r < g->h; r++) {
            int sy = gy + r - y0;
            if ((unsigned)sy >= (unsigned)h) continue;
            for (int q = 0; q < g->w; q++) {
                uint8_t a = bm[r * g->w + q];
                if (!a) continue;
                int sx = gx + q - x0;
                if (sx < clipX0 || sx >= clipX1) continue;
                uint16_t &d = px[sy * w + sx];
                d = blend565(a, c, d);
            }
        }
        x += adv + tracking;
    }
    return tw;
}

int Canvas::textOutline(const GaugeFont &f, int x, int y, const char *s, uint16_t fg, uint16_t outCol,
                        TextAlign align, int rad, uint8_t haloAlpha, bool tabular) {
    if (scale320to480) { x = (x * 3) / 2; y = (y * 4) / 3; }
    int tw = textWidth(f, s, 0, tabular);
    if (align == ALIGN_RIGHT) x -= tw;
    else if (align == ALIGN_CENTER) x -= tw / 2;
    int cell = tabular ? digitCell(f) : 0;
    if (rad < 1) rad = 1;
    if (rad > 2) rad = 2;

    while (*s) {
        uint16_t code = nextCode(s);
        const GaugeGlyph *g = findGlyph(f, code);
        if (!g) { x += f.ascent / 3; continue; }
        int adv = g->adv, ox = 0;
        if (tabular && isDigit(code)) { ox = (cell - g->adv) / 2; adv = cell; }

        int gx = x + ox + g->dx, gy = y - g->dy;
        if (gx + g->w + rad <= x0 + clipX0 || gx - rad >= x0 + clipX1 ||
            gy + g->h + rad <= y0 || gy - rad >= y0 + h) {
            x += adv;
            continue;
        }
        const uint8_t *bm = f.bitmap + g->offset;
        const int gw = g->w, gh = g->h;
        for (int r = -rad; r < gh + rad; r++) {
            int sy = gy + r - y0;
            if ((unsigned)sy >= (unsigned)h) continue;
            for (int q = -rad; q < gw + rad; q++) {
                int sx = gx + q - x0;
                if (sx < clipX0 || sx >= clipX1) continue;

                uint8_t coreA = (r >= 0 && r < gh && q >= 0 && q < gw) ? bm[r * gw + q] : 0;
                uint8_t maxDil = coreA;
                for (int dy = -rad; dy <= rad; dy++) {
                    int nr = r + dy;
                    if ((unsigned)nr >= (unsigned)gh) continue;
                    const uint8_t *rowBm = bm + nr * gw;
                    for (int dx = -rad; dx <= rad; dx++) {
                        if (rad == 2 && (dx * dx + dy * dy > 5)) continue;
                        int nq = q + dx;
                        if ((unsigned)nq >= (unsigned)gw) continue;
                        uint8_t na = rowBm[nq];
                        if (na > maxDil) maxDil = na;
                    }
                }
                if (!maxDil) continue;
                uint16_t &d = px[sy * w + sx];
                uint8_t outA = (haloAlpha == 255) ? maxDil : (uint8_t)(((uint16_t)maxDil * haloAlpha) >> 8);
                if (outA) d = blend565(outA, outCol, d);
                if (coreA) d = blend565(coreA, fg, d);
            }
        }
        x += adv;
    }
    return tw;
}
