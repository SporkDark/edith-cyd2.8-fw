// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// Pure ELM327 reply parsing — no hardware, unit-tested in test/test_native.
// Replies are expected compacted: upper-case, spaces/CR/LF removed ("410C1AF8").
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _MSC_VER
#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
#endif

enum ObdResult : uint8_t { OBD_OK, OBD_NODATA, OBD_BAD };

inline constexpr float obdFuelTrimPercent(uint8_t raw) {
    return (raw / 1.28f) - 100.0f;
}

inline int obdHexByte(const char *p) {
    auto h = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (!p[0] || !p[1]) return -1;
    int a = h(p[0]), b = h(p[1]);
    return (a < 0 || b < 0) ? -1 : a * 16 + b;
}

// Mode 01 PID 03 carries two independent one-byte fuel-system status fields.
inline ObdResult obdParseFuelStatus(const char *resp, float &system1, float &system2) {
    const char *p = strstr(resp, "4103");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *data = p + 4;
    if (strlen(data) < 4) return OBD_BAD;
    int a = obdHexByte(data), b = obdHexByte(data + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    system1 = (float)a;
    system2 = (float)b;
    return OBD_OK;
}

// Generic values are decoded here; unsupported PIDs remain gated by ECU bitmap.
// Several ECUs may answer; the first "41<pid>" wins.
inline ObdResult obdParsePid(const char *resp, uint8_t pid, float &out) {
    char tag[5];
    snprintf(tag, sizeof tag, "41%02X", pid);
    const char *p = strstr(resp, tag);          // data from any ECU wins over another's NO DATA
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *data = p + 4;
    // Check the response is long enough before reading payload bytes; malformed/truncated
    // replies must not make obdHexByte inspect beyond the terminating NUL.
    size_t dataLen = strlen(data);
    int A = dataLen >= 2 ? obdHexByte(data) : -1;
    if (A < 0) return OBD_BAD;
    switch (pid) {
        case 0x04: { // calculated engine load, % (skip 0xFF or prefer non-zero from multi-ECU)
            int best = (A != 0xFF) ? A : -1;
            for (const char *q = strstr(p + 4, tag); q; q = strstr(q + 4, tag)) {
                int v = obdHexByte(q + 4);
                if (v >= 0 && v != 0xFF && (best < 0 || best == 0)) best = v;
            }
            if (best < 0) return OBD_BAD;
            out = best * (100.0f / 255.0f);
            return OBD_OK;
        }
        case 0x06: case 0x07: case 0x08: case 0x09:           // fuel trim bank 1/2, %
            out = obdFuelTrimPercent((uint8_t)A);
            return OBD_OK;
        case 0x0A: out = A * 3.0f; return OBD_OK;             // fuel pressure, kPa
        case 0x0C: {
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            if (B < 0) return OBD_BAD;
            out = (A * 256 + B) / 4.0f;
            return OBD_OK;
        }
        case 0x0D: {
            int best = A;
            for (const char *q = strstr(p + 4, tag); q; q = strstr(q + 4, tag)) {
                int v = obdHexByte(q + 4);
                if (v > best) best = v;
            }
            out = (float)best;
            return OBD_OK;
        }
        case 0x05:
        case 0x0F: { // Coolant / IAT: 0xFF (215 C) is Start-Stop/invalid sentinel
            int validA = (A != 0xFF) ? A : -1;
            if (validA < 0) {
                for (const char *q = strstr(p + 4, tag); q; q = strstr(q + 4, tag)) {
                    int v = obdHexByte(q + 4);
                    if (v >= 0 && v != 0xFF) { validA = v; break; }
                }
            }
            if (validA < 0) return OBD_BAD;
            out = validA - 40.0f;
            return OBD_OK;
        }
        case 0x0B: { // MAP, kPa (skip 0..9 / 0xFF from TCU in multi-ECU replies)
            int validA = (A >= 10 && A != 0xFF) ? A : -1;
            if (validA < 0) {
                for (const char *q = strstr(p + 4, tag); q; q = strstr(q + 4, tag)) {
                    int v = obdHexByte(q + 4);
                    if (v >= 10 && v != 0xFF) { validA = v; break; }
                }
            }
            if (validA < 0) return OBD_BAD;
            out = (float)validA;
            return OBD_OK;
        }
        case 0x70: { // SAE J1979 Boost Pressure Control (kPa): A=flags, B..C=cmd, D..E=actual * 0.03125
            if (dataLen >= 10 && (A & 0x02)) {
                int D = obdHexByte(data + 6), E = obdHexByte(data + 8);
                if (D >= 0 && E >= 0) {
                    float v = ((D * 256) + E) * 0.03125f;
                    if (v >= 10.0f && v <= 450.0f) { out = v; return OBD_OK; }
                }
            }
            if (dataLen >= 6 && (A & 0x01)) {
                int B = obdHexByte(data + 2), C = obdHexByte(data + 4);
                if (B >= 0 && C >= 0) {
                    float v = ((B * 256) + C) * 0.03125f;
                    if (v >= 10.0f && v <= 450.0f) { out = v; return OBD_OK; }
                }
            }
            return OBD_BAD;
        }
        case 0x10: {                                           // MAF, g/s = (256*A+B)/100
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            if (B < 0) return OBD_BAD;
            out = (A * 256 + B) / 100.0f;
            return OBD_OK;
        }
        case 0x11: out = A * 100.0f / 255.0f; return OBD_OK;   // absolute throttle position, %
        case 0x14: out = A / 200.0f; return OBD_OK;            // O2 sensor 1 voltage, V
        case 0x24: {                                           // wide-range O2 sensor 1 lambda
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            // λ lives in A/B; the C/D pair (sensor's own voltage) is informational, so a
            // truncated reply still gives us a usable number instead of nothing.
            if (B < 0) return OBD_BAD;
            // J1979 gives PID $24 A/B already as LAMBDA = (A*256+B)/32768 (1.000 = stoich),
            // not as an equivalence ratio — the old code inverted it, so a rich 0.85 λ
            // arrived as 1.176 and the AFR derived from it read lean by the same amount.
            float lambda = ((A * 256 + B) * 2.0f) / 65536.0f;
            // A cold/unpowered wideband reports λ = 0.000 and a faulted one can report any
            // nonsense. Gasoline cannot burn below ~0.5 (AFR 7.4) or above ~2.0 (AFR 29), so
            // outside that window the number is a sensor state, not a mixture — publish "--"
            // instead of an AFR cell stuck at 0.0 and coloured as extreme rich.
            if (lambda < 0.50f || lambda > 2.00f) return OBD_BAD;
            out = lambda;
            return OBD_OK;
        }
        case 0x0E: out = A / 2.0f - 64.0f; return OBD_OK;      // timing advance, ° before TDC
        case 0x33: { // barometric pressure, kPa (valid ambient range 50..120 kPa)
            int validA = (A >= 50 && A <= 120) ? A : -1;
            if (validA < 0) {
                for (const char *q = strstr(p + 4, tag); q; q = strstr(q + 4, tag)) {
                    int v = obdHexByte(q + 4);
                    if (v >= 50 && v <= 120) { validA = v; break; }
                }
            }
            if (validA < 0) return OBD_BAD;
            out = (float)validA;
            return OBD_OK;
        }
        case 0x42: {                                           // control module voltage, V
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            if (B < 0) return OBD_BAD;
            out = (A * 256 + B) / 1000.0f;
            return OBD_OK;
        }
        case 0x46:
        case 0x5C: { // Ambient / Engine oil temp: filter 0xFF (215 C) invalid sentinel
            if (A == 0xFF) return OBD_BAD;
            out = A - 40.0f;
            return OBD_OK;
        }
        case 0x49: out = A * 100.0f / 255.0f; return OBD_OK;   // accelerator pedal position D, %
        case 0x5E: {                                           // engine fuel rate, L/h
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            if (B < 0) return OBD_BAD;
            out = (A * 256 + B) / 20.0f;
            return OBD_OK;
        }
        case 0x2C: out = A * 100.0f / 255.0f; return OBD_OK;   // commanded EGR, %
        case 0x2F: out = A * 100.0f / 255.0f; return OBD_OK;   // fuel tank level, %
        case 0x5B: out = A * 100.0f / 255.0f; return OBD_OK;   // hybrid battery remaining life, %
        case 0x77: { // Charge Air Cooler Temperature (CACT): A = sensor bitmask, B = B1S1, C = B1S2
            int B = dataLen >= 4 ? obdHexByte(data + 2) : -1;
            int C = dataLen >= 6 ? obdHexByte(data + 4) : -1;
            int raw = ((A & 0x01) && B >= 0) ? B : (((A & 0x02) && C >= 0) ? C : B);
            if (raw < 0) return OBD_BAD;
            float t = raw - 40.0f;
            if (t < -40.0f || t > 200.0f) return OBD_BAD;
            out = t;
            return OBD_OK;
        }
        default:   return OBD_BAD;
    }
}

// ATRV reply, e.g. "13.9V". Accepts 5..20 V.
inline ObdResult obdParseVolt(const char *resp, float &out) {
    float v = (float)atof(resp);
    if (v <= 5 || v >= 20) return OBD_BAD;
    out = v;
    return OBD_OK;
}

// AFR from a *wideband* lambda (PID $24): the only real number the bus can give.
inline float obdAfrFromLambda(float lambda, float stoich) { return lambda * stoich; }

// AFR estimated from a *narrowband* switching probe (PID $14, 0.000-1.275 V).
// Read this before using it: a switching sensor is a switch. In closed loop the ECU
// dithers it across stoich and the voltage sits wherever the last transition happened,
// so the curve below describes the transfer characteristic, not a measurement. It is
// useful on an open-loop/full-throttle pull and misleading at cruise, which is why the
// caller keeps the lambda path first and labels the cell when it had to use this one.
// Piecewise-linear through the shop-tool points, clamped to the curve's own ends.
inline float obdAfrFromNarrowband(float volts) {
    static const float kV[] = {0.05f, 0.15f, 0.30f, 0.45f, 0.60f, 0.75f, 0.90f, 1.10f};
    static const float kA[] = {19.0f, 17.0f, 16.0f, 14.7f, 13.5f, 12.5f, 11.5f, 11.0f};
    const int n = sizeof kV / sizeof kV[0];
    if (volts <= kV[0]) return kA[0];
    if (volts >= kV[n - 1]) return kA[n - 1];
    for (int i = 1; i < n; i++) {
        if (volts <= kV[i]) {
            const float t = (volts - kV[i - 1]) / (kV[i] - kV[i - 1]);
            return kA[i - 1] + t * (kA[i] - kA[i - 1]);
        }
    }
    return kA[n - 1];
}

// ---- adapter selection (Bluetooth scan) ---------------------------------------------
// "AA:BB:CC:DD:EE:FF" (either case).
inline bool obdValidMac(const char *m) {
    if (!m || strlen(m) != 17) return false;
    for (int i = 0; i < 17; i++) {
        char c = m[i];
        bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (i % 3 == 2 ? c != ':' : !hex) return false;
    }
    return true;
}

// Does a Bluetooth name look like an ELM327-type adapter? `preferred` (OBD_BT_NAME)
// matches exactly; otherwise a known brand/keyword anywhere in the name, case-insensitive.
// Kept specific on purpose: a bare "ELM" would also match "HELMET" intercoms, which
// riders very likely have nearby.
inline bool obdNameLooksLikeAdapter(const char *name, const char *preferred) {
    if (!name || !*name) return false;
    char up[64];
    size_t n = 0;
    for (; name[n] && n < sizeof(up) - 1; n++) {
        char c = name[n];
        up[n] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
    }
    up[n] = 0;
    if (preferred && *preferred && !strcasecmp(name, preferred)) return true;
    static const char *const kHints[] = {
        "OBD", "ELM327", "ELM 327", "V-LINK", "VLINK", "VEEPEAK", "KONNWEI", "VGATE",
        "ICAR", "CARISTA", "KIWI",
    };
    for (const char *h : kHints) if (strstr(up, h)) return true;
    return false;
}

// PID 9A, hybrid/EV battery: 41 9A A B C D E F. Voltage = (C*256+D)/64 V,
// current = signed (E*256+F)/10 A (SAE J1979-DA). Multi-frame on most cars: the
// caller must strip the "0:" / "1:" frame numbers first (ObdSource::elm does).
inline ObdResult obdParseHybrid(const char *resp, float &volts, float &amps) {
    const char *p = strstr(resp, "419A");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    int b[6];
    for (int i = 0; i < 6; i++)
        if ((b[i] = obdHexByte(p + 4 + i * 2)) < 0) return OBD_BAD;
    volts = (b[2] * 256 + b[3]) / 64.0f;
    amps = (int16_t)(uint16_t)(b[4] * 256 + b[5]) / 10.0f;
    return OBD_OK;
}

// Supported-PID bitmask of one page: "4100BE3EB811" -> 0xBE3EB811 (base 0x00: bit 31 =
// PID 01). Base 0x20 reads "4120…" (PIDs 21-40), 0x40 "4140…" and so on.
// Several ECUs may answer; their masks are OR-ed. 0 = no valid reply.
inline uint32_t obdSupportedPidsPage(const char *resp, uint8_t base) {
    char tag[5];
    snprintf(tag, sizeof tag, "41%02X", base);
    uint32_t mask = 0;
    for (const char *p = strstr(resp, tag); p; p = strstr(p + 4, tag)) {
        uint32_t m = 0;
        int i = 0;
        for (; i < 4; i++) {
            int b = obdHexByte(p + 4 + i * 2);
            if (b < 0) break;
            m = (m << 8) | (uint32_t)b;
        }
        if (i == 4) mask |= m;
    }
    return mask;
}
inline uint32_t obdSupportedPids(const char *resp) { return obdSupportedPidsPage(resp, 0x00); }
inline bool obdPidSupported(uint32_t mask, uint8_t pid, uint8_t base = 0x00) {
    return pid > base && pid <= base + 0x20 && ((mask >> (32 - (pid - base))) & 1);
}

// ---- DTC (Diagnostic Trouble Codes) -------------------------------------------
// Mode 03 reply: "43 01 23 45 67 ..." (each DTC = 2 bytes). Max 5 codes per reply.
// Multi-frame: "0: 43 01 23 45 67 89 AB\n1: CD EF 00 00 00 00 00" (caller strips frame numbers).
// Returns number of DTCs parsed, fills dtcCodes[] with "P0123" style strings.
inline int obdParseDTC(const char *resp, char dtcCodes[][8], int maxCodes) {
    const char *p = strstr(resp, "43");
    if (!p) return 0;
    p += 2;
    int count = 0;
    while (*p && count < maxCodes) {
        int b1 = obdHexByte(p);
        int b2 = obdHexByte(p + 2);
        if (b1 < 0 || b2 < 0) break;
        if (b1 == 0 && b2 == 0) break;  // 00 00 = no more codes
        char typeChar;
        switch ((b1 >> 6) & 0x03) {
            case 0: typeChar = 'P'; break;  // Powertrain
            case 1: typeChar = 'C'; break;  // Chassis
            case 2: typeChar = 'B'; break;  // Body
            case 3: typeChar = 'U'; break;  // Network
        }
        snprintf(dtcCodes[count], 8, "%c%1X%1X%02X", typeChar, (b1 >> 4) & 0x03, b1 & 0x0F, b2);
        count++;
        p += 4;
    }
    return count;
}

// Mode 04 reply: "44" = clear successful
inline bool obdClearDTC_OK(const char *resp) {
    return strstr(resp, "44") != nullptr;
}

// ---- Universal Hybrid / EV HV Battery Parsers ------------------------------------
inline ObdResult obdParseToyG3Blocks(const char *resp, float blocks[14], uint8_t &count) {
    count = 0;
    const char *p = strstr(resp, "6181");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    size_t len = strlen(d);
    for (int i = 0; i < 14; i++) {
        if ((size_t)(i * 4 + 4) > len) break;
        int hi = obdHexByte(d + i * 4);
        int lo = obdHexByte(d + i * 4 + 2);
        if (hi < 0 || lo < 0) break;
        float v = (hi * 256 + lo) * 79.99f / 65535.0f;
        if (v < 3.0f || v > 25.0f) break;
        blocks[count++] = v;
    }
    return count >= 4 ? OBD_OK : OBD_BAD;
}

inline ObdResult obdParseToyG3Temps(const char *resp, float temps[3], uint8_t &count) {
    count = 0;
    const char *p = strstr(resp, "6187");
    size_t skip = 4;
    if (!p) { p = strstr(resp, "61D4"); skip = 4; }
    if (!p) { p = strstr(resp, "6200D3"); skip = 6; }
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + skip;
    size_t len = strlen(d);
    for (int i = 0; i < 3; i++) {
        if ((size_t)(i * 2 + 2) > len) break;
        int b = obdHexByte(d + i * 2);
        if (b < 0) break;
        float t = b - 40.0f;
        if (t >= -30.0f && t <= 95.0f) temps[count++] = t;
    }
    return count >= 1 ? OBD_OK : OBD_BAD;
}

inline ObdResult obdParseToyG3Current(const char *resp, float &amps) {
    const char *p = strstr(resp, "6198");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    if (strlen(d) < 4) return OBD_BAD;
    int a = obdHexByte(d), b = obdHexByte(d + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    float v = ((a * 256 + b) - 32768) / 100.0f;
    if (v < -250.0f || v > 250.0f) return OBD_BAD;
    amps = v;
    return OBD_OK;
}

inline ObdResult obdParseToyG3Soc(const char *resp, float &soc) {
    const char *p = strstr(resp, "61C3");
    size_t skip = 4;
    if (!p) { p = strstr(resp, "415B"); skip = 4; }
    if (!p) { p = strstr(resp, "62005B"); skip = 6; }
    if (!p) { p = strstr(resp, "627A76"); skip = 6; }
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + skip;
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    float s = a * 100.0f / 255.0f;
    if (s < 0.0f || s > 100.0f) return OBD_BAD;
    soc = s;
    return OBD_OK;
}

inline ObdResult obdParseToyG2Ce(const char *resp, float &soc, float &amps, float blocks[14], uint8_t &count) {
    count = 0;
    const char *p = strstr(resp, "61CE");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    size_t len = strlen(d);
    if (len < 6) return OBD_BAD;
    int b0 = obdHexByte(d), b1 = obdHexByte(d + 2), b2 = obdHexByte(d + 4);
    if (b0 < 0 || b1 < 0 || b2 < 0) return OBD_BAD;
    float s = b0 * 0.5f;
    if (s < 0.0f || s > 100.0f) return OBD_BAD;
    soc = s;
    amps = (2.56f * b1 + 0.01f * b2) - 327.68f;
    for (int i = 0; i < 6; i++) {
        size_t off = 6 + (size_t)i * 4;
        if (off + 4 > len) break;
        int hi = obdHexByte(d + off), lo = obdHexByte(d + off + 2);
        if (hi < 0 || lo < 0) break;
        float v = (2.56f * hi + 0.01f * lo) - 327.68f;
        if (v < 5.0f || v > 25.0f) break;
        blocks[count++] = v;
    }
    return OBD_OK;
}

inline ObdResult obdParseToyG2D0(const char *resp, float &minV, float &maxV) {
    const char *p = strstr(resp, "61D0");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    if (strlen(d) < 28) return OBD_BAD;
    int j = obdHexByte(d + 18), k = obdHexByte(d + 20);
    int m = obdHexByte(d + 24), n = obdHexByte(d + 26);
    if (j < 0 || k < 0 || m < 0 || n < 0) return OBD_BAD;
    float lo = (2.56f * j + 0.01f * k) - 327.68f;
    float hi = (2.56f * m + 0.01f * n) - 327.68f;
    if (lo < 5.0f || hi > 25.0f || lo > hi) return OBD_BAD;
    minV = lo;
    maxV = hi;
    return OBD_OK;
}

inline ObdResult obdParseToyG2Cf(const char *resp, float temps[3], uint8_t &count, int8_t &fanLvl) {
    count = 0;
    const char *p = strstr(resp, "61CF");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    size_t len = strlen(d);
    if (len < 18) return OBD_BAD;
    int fan = obdHexByte(d + 16);
    fanLvl = (fan >= 0 && fan <= 6) ? (int8_t)fan : -1;
    const size_t idxPairs[3] = {20, 24, 28};
    for (int i = 0; i < 3; i++) {
        size_t off = idxPairs[i];
        if (off + 4 > len) break;
        int hi = obdHexByte(d + off), lo = obdHexByte(d + off + 2);
        if (hi < 0 || lo < 0) break;
        float t = (256 * hi + lo) / 100.0f - 327.68f;
        if (t >= -30.0f && t <= 95.0f) temps[count++] = t;
    }
    return (count >= 1 || fanLvl >= 0) ? OBD_OK : OBD_BAD;
}

inline ObdResult obdParseHyuKia220101(const char *resp, float &soc, float &packV, float &packA,
                                       float &minV, uint8_t &minIdx, float &maxV, uint8_t &maxIdx, float &tempMax) {
    const char *p = strstr(resp, "620101");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 54) return OBD_BAD;
    int b[27];
    for (int i = 0; i < 27; i++) {
        b[i] = obdHexByte(d + i * 2);
        if (b[i] < 0) return OBD_BAD;
    }
    float s = b[4] * 0.5f;
    float pv = ((b[12] << 8) | b[13]) / 10.0f;
    if (s < 0.0f || s > 100.0f || pv < 50.0f || pv > 900.0f) return OBD_BAD;
    soc = s;
    packA = (int16_t)(uint16_t)((b[10] << 8) | b[11]) / 10.0f;
    packV = pv;
    tempMax = (float)(int8_t)(uint8_t)b[14];
    maxV = b[23] / 50.0f;
    maxIdx = (uint8_t)b[24];
    minV = b[25] / 50.0f;
    minIdx = (uint8_t)b[26];
    return OBD_OK;
}

// ---- Universal Diesel DPF Monitor Parsers ----------------------------------------
inline ObdResult obdParseDpfStdDiffP(const char *resp, float &mbar) {
    const char *p = strstr(resp, "417A");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    size_t len = strlen(d);
    if (len < 4) return OBD_BAD;
    int a = obdHexByte(d), b = obdHexByte(d + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    // SAE J1979 5-byte PID 7A: A = sensor support bitmask, B..C = Bank 1 diff pressure (0.01 kPa/bit = 0.1 mbar/bit)
    if (len >= 10 && strncmp(d + 4, "417A", 4) != 0 && (a & 0x01)) {
        int c = obdHexByte(d + 4);
        if (c >= 0) {
            int16_t raw = (int16_t)((b << 8) | c);
            float v = raw * 0.1f;
            if (v < 0.0f) v = 0.0f;
            if (v <= 1500.0f) {
                mbar = v;
                return OBD_OK;
            }
        }
    }
    float v = (float)(a * 256 + b); // 0.1 kPa/bit == 1 mbar/bit (2-byte variant)
    if (v < 0.0f || v > 1500.0f) return OBD_BAD;
    mbar = v;
    return OBD_OK;
}

inline ObdResult obdParseDpfStdTemp(const char *resp, float &tempC) {
    const char *p = strstr(resp, "417C");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    if (strlen(d) < 4) return OBD_BAD;
    int a = obdHexByte(d), b = obdHexByte(d + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    float t = (a * 256 + b) / 10.0f - 40.0f;
    if (t < -40.0f || t > 1000.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

// Mode 01 PID 78 (EGT Bank 1): 41 78 <mask> <S1hi S1lo> <S2hi S2lo> <S3hi S3lo> <S4hi S4lo>
// Returns the highest valid supported sensor temperature in deg C (covers cars lacking 017C, e.g. BMW U11 B47).
inline ObdResult obdParseDpfStdEgt78(const char *resp, float &tempC) {
    const char *p = strstr(resp, "4178");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    size_t len = strlen(d);
    if (len < 6) return OBD_BAD;
    int mask = obdHexByte(d);
    if (mask < 0) return OBD_BAD;
    float best = -999.0f;
    int found = 0;
    for (int i = 0; i < 4; i++) {
        if (!((mask >> i) & 1)) continue;
        size_t off = 2 + (size_t)i * 4;
        if (off + 4 > len) break;
        int a = obdHexByte(d + off), b = obdHexByte(d + off + 2);
        if (a < 0 || b < 0) break;
        float t = (a * 256 + b) / 10.0f - 40.0f;
        if (t > -35.0f && t <= 1000.0f) {
            if (t > best) best = t;
            found++;
        }
    }
    if (!found) return OBD_BAD;
    tempC = best;
    return OBD_OK;
}

inline ObdResult obdParseUds16(const char *resp, const char *tag6, uint16_t &raw) {
    const char *p = strstr(resp, tag6);
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + strlen(tag6);
    if (strlen(d) < 4) return OBD_BAD;
    int a = obdHexByte(d), b = obdHexByte(d + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    raw = (uint16_t)((a << 8) | b);
    return OBD_OK;
}

inline ObdResult obdParseRenRegen(const char *resp, bool &active) {
    const char *p = strstr(resp, "622056");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    // Renault/Dacia 1.5 dCi (222056): mode = A & 0x0F
    // 0=idle, 1=normal driving (NOT regen!), 2=pre-heat, 3=regen active, 4+=cooldown/done
    int mode = a & 0x0F;
    active = (mode == 2 || mode == 3);
    return OBD_OK;
}

// BMW EGS / 7DCT300 Transmission live gear (ATSH 6F1, ATCEA 18, ATCRA 618 -> 22DA2E)
// Verified on BMW X1 U11 (WBA11EG0505109476, 7DCT300, ELM327 v1.5):
//   618 F1 05 62 DA 2E <cur> <target>
//   N = 00 00, R = 01 01, 1st = 03 04 (03..09 -> gears 1..7; 02 = P/trans -> unknown)
inline ObdResult obdParseBmwGear(const char *resp, int &gear) {
    const char *p = strstr(resp, "62DA2E");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 2) return OBD_BAD;
    int g = obdHexByte(d);
    if (g < 0 || g > 9) return OBD_BAD;
    if (g == 0x00) { gear = 0;  return OBD_OK; } // N
    if (g == 0x01) { gear = -2; return OBD_OK; } // R
    if (g == 0x02) return OBD_BAD;               // P / unassigned transition
    gear = g - 2;                                // 0x03..0x09 -> 1st..7th
    return OBD_OK;
}

// BMW U11 DDE Oil Temp candidate (ATSH 6F1, ATCEA 12, ATCRA 612 -> 224425)
// Cold BMW X1 U11 capture: 612 F1 05 62 44 25 00 60 -> s16(0x0060)/10 = 9.6 C
inline ObdResult obdParseBmwOil224425(const char *resp, float &tempC) {
    uint16_t raw = 0;
    if (obdParseUds16(resp, "624425", raw) != OBD_OK || raw == 0xFFFF) return OBD_BAD;
    float t = (float)(int16_t)raw * 0.1f;
    if (t < -40.0f || t > 180.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

inline ObdResult obdParseMazdaRegen(const char *resp, bool &active) {
    const char *p = strstr(resp, "620380");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    active = (a & 0x01) != 0;
    return OBD_OK;
}

inline ObdResult obdParseDpfUdsDiffP(const char *resp, const char *tag6, float &mbar) {
    const char *p = strstr(resp, tag6);
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + strlen(tag6);
    size_t len = strlen(d);
    if (len < 4) return OBD_BAD;
    int a = obdHexByte(d), b = obdHexByte(d + 2);
    if (a < 0 || b < 0) return OBD_BAD;
    if (len >= 6 && (a & 0x01)) {
        int c = obdHexByte(d + 4);
        if (c >= 0) {
            int16_t raw = (int16_t)((b << 8) | c);
            float v = raw * 0.1f;
            if (v < 0.0f) v = 0.0f;
            if (v <= 1500.0f) { mbar = v; return OBD_OK; }
        }
    }
    float v = (float)(a * 256 + b);
    if (v < 0.0f || v > 1500.0f) return OBD_BAD;
    mbar = v;
    return OBD_OK;
}

inline ObdResult obdParseVagDistKm(const char *resp, float &km) {
    const char *p = strstr(resp, "621156");
    if (!p) p = strstr(resp, "621154");
    if (!p) p = strstr(resp, "62208D");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    size_t len = strlen(d);
    if (len >= 8) {
        int a = obdHexByte(d), b = obdHexByte(d + 2);
        int c = obdHexByte(d + 4), e = obdHexByte(d + 6);
        if (a < 0 || b < 0 || c < 0 || e < 0) return OBD_BAD;
        float v = (a == 0 && b == 0)
            ? ((c * 256 + e) / 1000.0f)
            : (((float)a * 16777216.0f + (float)b * 65536.0f + (float)c * 256.0f + (float)e) / 1000.0f);
        if (v < 0.0f || v > 50000.0f) return OBD_BAD;
        km = v;
        return OBD_OK;
    }
    if (len >= 4) {
        int a = obdHexByte(d), b = obdHexByte(d + 2);
        if (a < 0 || b < 0) return OBD_BAD;
        float v = (float)(a * 256 + b);
        if (v < 0.0f || v > 50000.0f) return OBD_BAD;
        km = v;
        return OBD_OK;
    }
    return OBD_BAD;
}

inline ObdResult obdParseAtfByte(const char *resp, const char *tag6, float &tempC) {
    const char *p = strstr(resp, tag6);
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + strlen(tag6);
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    float t = a - 40.0f;
    if (t < -40.0f || t > 200.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

// VAG DSG TCU (7E1: 222104) transmission oil temp (DQ250 / DQ381 / DQ500)
inline ObdResult obdParseVagDsgTemp(const char *resp, float &tempC) {
    const char *p = strstr(resp, "622104");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    size_t len = strlen(d);
    if (len >= 4) {
        int a = obdHexByte(d), b = obdHexByte(d + 2);
        if (a >= 0 && b >= 0) {
            uint16_t raw = (uint16_t)((a << 8) | b);
            if (raw >= 2331 && raw <= 4331) {
                tempC = (raw - 2731) / 10.0f;
                return OBD_OK;
            }
        }
    }
    if (len >= 2) {
        int a = obdHexByte(d);
        if (a < 0) return OBD_BAD;
        float t = (a <= 150) ? (float)a : ((a <= 230) ? ((float)a - 40.0f) : -999.0f);
        if (t >= -40.0f && t <= 180.0f) {
            tempC = t;
            return OBD_OK;
        }
    }
    return OBD_BAD;
}

// Ford TDCi / EcoBlue / Ranger DPF soot load % (22057B or 22042C)
inline ObdResult obdParseFordSootPct(const char *resp, const char *tag6, float &pct) {
    const char *p = strstr(resp, tag6);
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + strlen(tag6);
    size_t len = strlen(d);
    if (len < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    float v = -1.0f;
    if (len >= 4) {
        int b = obdHexByte(d + 2);
        if (b < 0) return OBD_BAD;
        if (strcmp(tag6, "62057B") == 0 && a == 0 && b <= 100) v = (float)b;
        else v = ((a << 8) | b) * 100.0f / 65535.0f;
    } else if (strcmp(tag6, "62057B") == 0 && a <= 100) {
        v = (float)a;
    }
    if (v < 0.0f || v > 120.0f) return OBD_BAD;
    pct = (v > 100.0f) ? 100.0f : v;
    return OBD_OK;
}

// ISO 14229 UDS DPF temp mirror (e.g. 22F47C -> 62F47C + A B)
inline ObdResult obdParseDpfUdsTemp(const char *resp, const char *tag6, float &tempC) {
    uint16_t raw = 0;
    ObdResult r = obdParseUds16(resp, tag6, raw);
    if (r != OBD_OK) return r;
    float t = (float)raw / 10.0f - 40.0f;
    if (t < -40.0f || t > 1000.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

// Ford transmission / DPS6 clutch temp (7E1/7E0: 221674 -> (raw/8 F) -> C)
inline ObdResult obdParseFordAtf1674(const char *resp, float &tempC) {
    uint16_t raw = 0;
    ObdResult r = obdParseUds16(resp, "621674", raw);
    if (r != OBD_OK) return r;
    float f = (float)(int16_t)raw / 8.0f;
    float c = (f - 32.0f) * 5.0f / 9.0f;
    if (c < -40.0f || c > 220.0f) return OBD_BAD;
    tempC = c;
    return OBD_OK;
}

// Toyota global ATF pan temp (7E0/7E1: 2182 -> ((raw*0.07 - 400)/10 F) -> C)
inline ObdResult obdParseToyAtf2182(const char *resp, float &tempC) {
    uint16_t raw = 0;
    ObdResult r = obdParseUds16(resp, "6182", raw);
    if (r != OBD_OK) return r;
    float f = (float)raw * 0.007f - 40.0f;
    float c = (f - 32.0f) * 5.0f / 9.0f;
    if (c < -40.0f || c > 200.0f) return OBD_BAD;
    tempC = c;
    return OBD_OK;
}

// Opel / Vauxhall / GM CDTi DPF soot load % (7E0: 223275 or 22336A)
inline ObdResult obdParseOpelSootPct(const char *resp, const char *tag6, float &pct) {
    const char *p = strstr(resp, tag6);
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + strlen(tag6);
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    float v = 0.0f;
    if (strcmp(tag6, "623275") == 0) v = (a <= 100) ? (float)a : ((float)a * 100.0f / 255.0f);
    else v = (float)a * 100.0f / 255.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 100.0f) v = 100.0f;
    pct = v;
    return OBD_OK;
}

// Opel / Vauxhall / GM CDTi DPF regen status (7E0: 223274)
inline ObdResult obdParseOpelRegen(const char *resp, bool &active) {
    const char *p = strstr(resp, "623274");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    active = (a > 0);
    return OBD_OK;
}

// Subaru Lineartronic CVT fluid temp (7E1: 221017 -> A - 50 C)
inline ObdResult obdParseSubaruCvtTemp(const char *resp, float &tempC) {
    const char *p = strstr(resp, "621017");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 6;
    if (strlen(d) < 2) return OBD_BAD;
    int a = obdHexByte(d);
    if (a < 0) return OBD_BAD;
    float t = (float)a - 50.0f;
    if (t < -40.0f || t > 200.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

// Mitsubishi Triton / Pajero Sport ATF temp (7E1: 2102 -> byte F - 40 C)
inline ObdResult obdParseMitsuAtf2102(const char *resp, float &tempC) {
    const char *p = strstr(resp, "6102");
    if (!p) return strstr(resp, "NODATA") ? OBD_NODATA : OBD_BAD;
    const char *d = p + 4;
    if (strlen(d) < 12) return OBD_BAD;
    int f = obdHexByte(d + 10);
    if (f < 0) return OBD_BAD;
    float t = (float)f - 40.0f;
    if (t < -40.0f || t > 200.0f) return OBD_BAD;
    tempC = t;
    return OBD_OK;
}

// ---- Mode 09 PID 02: VIN & WMI Brand Auto-Detection -----------------------------
enum VehicleBrand : uint8_t {
    BRAND_UNKNOWN = 0,
    BRAND_TOYOTA,
    BRAND_VAG,
    BRAND_FORD,
    BRAND_MAZDA,
    BRAND_RENAULT,
    BRAND_PSA,
    BRAND_OPEL,
    BRAND_BMW,
    BRAND_HYU_KIA,
    BRAND_ISUZU,
    BRAND_MITSUBISHI,
    BRAND_HONDA,
    BRAND_SUZUKI,
    BRAND_MERCEDES,
    BRAND_NISSAN,
    BRAND_SUBARU,
};

inline const char *obdBrandName(VehicleBrand b) {
    switch (b) {
        case BRAND_TOYOTA:     return "TOYOTA";
        case BRAND_VAG:        return "VAG";
        case BRAND_FORD:       return "FORD";
        case BRAND_MAZDA:      return "MAZDA";
        case BRAND_RENAULT:    return "RENAULT";
        case BRAND_PSA:        return "PSA";
        case BRAND_OPEL:       return "OPEL";
        case BRAND_BMW:        return "BMW";
        case BRAND_HYU_KIA:    return "HYU/KIA";
        case BRAND_ISUZU:      return "ISUZU";
        case BRAND_MITSUBISHI: return "MITSU";
        case BRAND_HONDA:      return "HONDA";
        case BRAND_SUZUKI:     return "SUZUKI";
        case BRAND_MERCEDES:   return "MB";
        case BRAND_NISSAN:     return "NISSAN";
        case BRAND_SUBARU:     return "SUBARU";
        default:               return "UNKNOWN";
    }
}

// Parses a Mode 09 PID 02 reply after ObdSource::elm() has stripped spaces/CR/LF and
// ISO-TP frame tags ("0:", "1:", "2:"). Handles both CAN concatenated payloads and
// multi-packet K-Line ("490201..." "490202...") replies.
inline bool obdParseVin(const char *resp, char vinOut[18]) {
    if (!resp || !vinOut) return false;
    vinOut[0] = 0;
    const char *p = strstr(resp, "490201");
    if (!p) return false;
    p += 6;
    int len = 0;
    while (*p && p[1] && len < 17) {
        // K-Line multi-packet header between chunks: "490202", "490203", ...
        if (strncmp(p, "49020", 5) == 0 && p[5] >= '2' && p[5] <= '9') {
            p += 6;
            continue;
        }
        int b = obdHexByte(p);
        if (b < 0) break;
        p += 2;
        if (b == 0x00) continue; // padding byte
        if (b >= 'a' && b <= 'z') b -= 32;
        if ((b >= 'A' && b <= 'Z') || (b >= '0' && b <= '9')) {
            vinOut[len++] = (char)b;
        } else {
            break;
        }
    }
    if (len != 17) {
        vinOut[0] = 0;
        return false;
    }
    vinOut[17] = 0;
    return true;
}

// Maps 17-char VIN WMI prefix to VehicleBrand. Checks 3-char prefixes BEFORE 2-char
// prefixes (e.g. JA3/JA4 = Mitsubishi before JA = Isuzu).
inline VehicleBrand obdBrandFromVin(const char *vin) {
    if (!vin || strlen(vin) < 3) return BRAND_UNKNOWN;
    struct WmiRule { const char *pfx; VehicleBrand brand; };
    static const WmiRule kWmi3[] = {
        { "JA3", BRAND_MITSUBISHI }, { "JA4", BRAND_MITSUBISHI }, { "JMB", BRAND_MITSUBISHI },
        { "MMB", BRAND_MITSUBISHI }, { "MMT", BRAND_MITSUBISHI }, { "6MM", BRAND_MITSUBISHI },
        { "4A3", BRAND_MITSUBISHI },
        { "SB1", BRAND_TOYOTA }, { "NMT", BRAND_TOYOTA }, { "MR0", BRAND_TOYOTA },
        { "MHF", BRAND_TOYOTA }, { "6T1", BRAND_TOYOTA }, { "AHT", BRAND_TOYOTA },
        { "LVG", BRAND_TOYOTA }, { "LFM", BRAND_TOYOTA },
        { "1VW", BRAND_VAG }, { "3VW", BRAND_VAG }, { "9BW", BRAND_VAG },
        { "TRU", BRAND_VAG }, { "AAV", BRAND_VAG }, { "LFV", BRAND_VAG },
        { "WF0", BRAND_FORD }, { "1FA", BRAND_FORD }, { "1FB", BRAND_FORD },
        { "1FC", BRAND_FORD }, { "1FD", BRAND_FORD }, { "1FM", BRAND_FORD },
        { "1FT", BRAND_FORD }, { "2FA", BRAND_FORD }, { "3FA", BRAND_FORD },
        { "6FP", BRAND_FORD }, { "MPB", BRAND_FORD }, { "MAJ", BRAND_FORD },
        { "NM0", BRAND_FORD }, { "MNB", BRAND_FORD },
        { "MM8", BRAND_MAZDA }, { "MM6", BRAND_MAZDA }, { "MM0", BRAND_MAZDA },
        { "1YV", BRAND_MAZDA }, { "3MZ", BRAND_MAZDA }, { "4F2", BRAND_MAZDA },
        { "VF1", BRAND_RENAULT }, { "UU1", BRAND_RENAULT }, { "VF6", BRAND_RENAULT },
        { "VS5", BRAND_RENAULT }, { "93Y", BRAND_RENAULT }, { "MNE", BRAND_RENAULT },
        { "VF3", BRAND_PSA }, { "VF7", BRAND_PSA }, { "VR3", BRAND_PSA },
        { "VR7", BRAND_PSA }, { "VR1", BRAND_PSA }, { "VXK", BRAND_PSA },
        { "VYS", BRAND_PSA },
        { "W0L", BRAND_OPEL }, { "W0V", BRAND_OPEL }, { "VXE", BRAND_OPEL },
        { "WBA", BRAND_BMW }, { "WBS", BRAND_BMW }, { "WBY", BRAND_BMW },
        { "WBX", BRAND_BMW }, { "WMW", BRAND_BMW }, { "4US", BRAND_BMW },
        { "5UX", BRAND_BMW }, { "MMF", BRAND_BMW },
        { "TMA", BRAND_HYU_KIA }, { "U5Y", BRAND_HYU_KIA }, { "MAL", BRAND_HYU_KIA },
        { "5NP", BRAND_HYU_KIA }, { "5XY", BRAND_HYU_KIA },
        { "MP1", BRAND_ISUZU }, { "4S2", BRAND_ISUZU },
        { "SHH", BRAND_HONDA }, { "SHS", BRAND_HONDA }, { "MRH", BRAND_HONDA },
        { "1HG", BRAND_HONDA }, { "2HG", BRAND_HONDA }, { "5FN", BRAND_HONDA },
        { "TSM", BRAND_SUZUKI }, { "MMS", BRAND_SUZUKI }, { "MA3", BRAND_SUZUKI },
        { "MHY", BRAND_SUZUKI },
        { "W1K", BRAND_MERCEDES }, { "W1N", BRAND_MERCEDES }, { "W1V", BRAND_MERCEDES },
        { "WME", BRAND_MERCEDES }, { "4JG", BRAND_MERCEDES }, { "55S", BRAND_MERCEDES },
        { "SJN", BRAND_NISSAN }, { "VSK", BRAND_NISSAN }, { "MNT", BRAND_NISSAN },
        { "1N4", BRAND_NISSAN }, { "3N1", BRAND_NISSAN }, { "5N1", BRAND_NISSAN },
        { "JF1", BRAND_SUBARU }, { "JF2", BRAND_SUBARU }, { "4S3", BRAND_SUBARU }, { "4S4", BRAND_SUBARU },
    };
    for (const WmiRule &r : kWmi3) {
        if (strncmp(vin, r.pfx, 3) == 0) return r.brand;
    }
    static const WmiRule kWmi2[] = {
        { "JT", BRAND_TOYOTA }, { "2T", BRAND_TOYOTA }, { "4T", BRAND_TOYOTA }, { "5T", BRAND_TOYOTA },
        { "WV", BRAND_VAG }, { "WA", BRAND_VAG }, { "WU", BRAND_VAG },
        { "TM", BRAND_VAG }, { "VS", BRAND_VAG }, { "WP", BRAND_VAG },
        { "JM", BRAND_MAZDA },
        { "KM", BRAND_HYU_KIA }, { "KN", BRAND_HYU_KIA },
        { "JA", BRAND_ISUZU },
        { "JH", BRAND_HONDA },
        { "JS", BRAND_SUZUKI },
        { "WD", BRAND_MERCEDES },
        { "JN", BRAND_NISSAN },
    };
    for (const WmiRule &r : kWmi2) {
        if (strncmp(vin, r.pfx, 2) == 0) return r.brand;
    }
    return BRAND_UNKNOWN;
}

// ---------------------------------------------------------------------------
// Suzuki SX4 / Swift (33920-81K3 CAN 11-bit 500k, ATSH 7E0 / ATCRA 7E8)
// Live stream: Mode 21 PID 00 -> 61 00 + 144 bytes (146 bytes / 0x92 total)
// Verified against real SX4 idle + ~2000 RPM captures & SZ Viewer reference.
// ---------------------------------------------------------------------------
struct SuzukiCan2100Data {
    float rpm      = 0.0f;
    float maf      = 0.0f;   // g/s
    float injMs    = 0.0f;   // ms
    float battV    = 0.0f;   // V
    float coolantC = 0.0f;   // °C
    float iatC     = 0.0f;   // °C
    float baroKpa  = 0.0f;   // kPa
    float speedKmh = 0.0f;   // km/h
    float ignDeg   = 0.0f;   // deg BTDC
    float loadPct  = 0.0f;   // %
    float tpsPct   = 0.0f;   // %
    float stftPct  = 0.0f;   // %
    float ltftPct  = 0.0f;   // %
    float o2V      = 0.0f;   // V
    uint8_t fuelStatus = 0;  // 1=Open loop, 2=Closed loop
};

inline ObdResult obdParseSuzukiCan2100(const char *resp, SuzukiCan2100Data &out) {
    if (!resp || !resp[0]) return OBD_NODATA;
    const char *p = strstr(resp, "6100");
    if (!p) {
        if (strstr(resp, "NODATA")) return OBD_NODATA;
        return OBD_BAD;
    }
    // Decode up to 146 bytes starting at 61 00
    uint8_t b[146];
    int n = 0;
    while (n < 146 && p[0] && p[1]) {
        int v = obdHexByte(p);
        if (v < 0) break;
        b[n++] = (uint8_t)v;
        p += 2;
    }
    if (n < 0x65) return OBD_BAD; // need at least up through 0x63..0x64 (battery mV)
    if (b[0] != 0x61 || b[1] != 0x00) return OBD_BAD;

    out.fuelStatus = b[0x11];
    out.coolantC   = (float)b[0x14] - 40.0f;
    out.o2V        = (float)b[0x17] * 0.005f;
    out.injMs      = (float)(((uint16_t)b[0x19] << 8) | b[0x1A]) * 0.001f;
    out.ignDeg     = (float)b[0x1D] * 0.5f - 64.0f;
    out.loadPct    = (float)b[0x24] * (100.0f / 255.0f);
    out.rpm        = (float)(((uint16_t)b[0x25] << 8) | b[0x26]) * 0.25f;
    out.maf        = (float)(((uint16_t)b[0x28] << 8) | b[0x29]) * 0.01f;
    out.speedKmh   = (float)b[0x2A];
    out.stftPct    = ((float)b[0x2C] - 128.0f) * (100.0f / 128.0f);
    out.iatC       = (float)b[0x2D] - 40.0f;
    out.baroKpa    = (float)b[0x2E];
    out.tpsPct     = (float)b[0x2F] * (100.0f / 255.0f);
    out.ltftPct    = ((float)b[0x33] - 128.0f) * (100.0f / 128.0f);
    out.battV      = (float)(((uint16_t)b[0x63] << 8) | b[0x64]) * 0.001f;
    return OBD_OK;
}
