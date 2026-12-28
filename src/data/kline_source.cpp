// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/kline_source.h"
#include "data/gauge_bus.h"

#ifdef ARDUINO
#include <Arduino.h>

static HardwareSerial sKlineSerial(KLINE_UART_NUM);

static bool klineTxRx(const uint8_t *tx, size_t txLen, uint8_t *rx, size_t rxMax, size_t &rxLen, uint32_t timeoutMs) {
    rxLen = 0;
    while (sKlineSerial.available()) sKlineSerial.read();
    sKlineSerial.write(tx, txLen);
    sKlineSerial.flush();

    // K-Line is single-wire half-duplex: skip echoed TX bytes first
    const uint32_t t0 = millis();
    size_t echoLeft = txLen;
    while (echoLeft > 0 && (millis() - t0) < timeoutMs) {
        if (sKlineSerial.available()) {
            sKlineSerial.read();
            echoLeft--;
        } else {
            delay(1);
        }
    }
    if (echoLeft > 0) return false;

    // Read ECU reply until frame length satisfied or idle gap expires
    uint32_t lastByteMs = millis();
    size_t expectedLen = 0;
    while ((millis() - t0) < timeoutMs && rxLen < rxMax) {
        if (sKlineSerial.available()) {
            uint8_t b = (uint8_t)sKlineSerial.read();
            rx[rxLen++] = b;
            lastByteMs = millis();
            if (rxLen == 2 && b >= 4 && b <= rxMax) expectedLen = b;
            if (expectedLen > 0 && rxLen >= expectedLen) break;
        } else {
            if (rxLen >= 4 && (millis() - lastByteMs) >= 18) break;
            delay(1);
        }
    }
    return rxLen >= 4;
}

static bool klineVerifyHonda(const uint8_t *rx, size_t rxLen) {
    if (rxLen < 4) return false;
    const uint8_t expected = klineHondaChecksum(rx, rxLen - 1);
    return rx[rxLen - 1] == expected;
}

static void klineLogHex(const char *tag, const uint8_t *buf, size_t len) {
    Serial.printf("[kline] %s (%u):", tag, (unsigned)len);
    for (size_t i = 0; i < len && i < 24; i++) Serial.printf(" %02X", buf[i]);
    Serial.println();
}

const char *KlineSource::name() const {
    switch (profile_) {
        case KLINE_PROF_HONDA_4P:   return "HONDA 4P";
        case KLINE_PROF_SMART_187K: return "KLINE 187K";
        default:                    return "KLINE KWP";
    }
}

void KlineSource::startUart(uint32_t baud) {
    sKlineSerial.begin(baud, SERIAL_8N1, KLINE_RX_PIN, KLINE_TX_PIN);
    while (sKlineSerial.available()) sKlineSerial.read();
}

void KlineSource::stopUart() {
    sKlineSerial.end();
}

void KlineSource::begin() {
    active_ = true;
    fails_ = 0;
    state_ = KL_INIT_PULSE;
    stateMs_ = millis();
    lastPollMs_ = 0;
    Serial.printf("[kline] begin profile=%s RX=%d TX=%d UART%d\n",
                  name(), KLINE_RX_PIN, KLINE_TX_PIN, KLINE_UART_NUM);
    bus::setLink(Link::Connecting, name());
}

void KlineSource::end() {
    if (!active_) return;
    stopUart();
    active_ = false;
    state_ = KL_IDLE;
}

void KlineSource::poll() {
    if (!active_) return;
    const uint32_t nowMs = millis();

    switch (profile_) {
        case KLINE_PROF_HONDA_4P:   pollHonda4p(nowMs);   break;
        case KLINE_PROF_SMART_187K: pollSmart187k(nowMs); break;
        default:                    pollStdKwp(nowMs);    break;
    }
}

// Honda 4-pin DLC (10,400 baud — Wave / PCX / Click / Forza / CBR / Scoopy / Dream):
//   1) Fast-init pulse: TX LOW 70 ms, HIGH 120 ms
//   2) Wake-up frame  : FE 04 72 8C  -> expect 0E 04 72 7C (checksum valid)
//   3) Init table     : 72 05 00 F0 99
//   4) Live table 0x17: 72 05 71 17 01 <chk> -> parse RPM, TPS, ECT, IAT, MAP, VOLT, SPEED
void KlineSource::pollHonda4p(uint32_t nowMs) {
    if (state_ == KL_INIT_PULSE) {
        stopUart();
        pinMode(KLINE_TX_PIN, OUTPUT);
        digitalWrite(KLINE_TX_PIN, LOW);
        delay(70);
        digitalWrite(KLINE_TX_PIN, HIGH);
        delay(120);
        startUart(10400);
        state_ = KL_WAKE;
        stateMs_ = nowMs;
        bus::setLink(Link::Connecting, "MOTO INIT");
        return;
    }

    if (state_ == KL_WAKE) {
        static const uint8_t kWake[4] = { 0xFE, 0x04, 0x72, 0x8C };
        static const uint8_t kInit[5] = { 0x72, 0x05, 0x00, 0xF0, 0x99 };
        uint8_t rx[32] = {};
        size_t rxLen = 0;

        bool wakeOk = klineTxRx(kWake, sizeof kWake, rx, sizeof rx, rxLen, 350);
        if (wakeOk) klineLogHex("wake_rx", rx, rxLen);

        if (wakeOk && klineVerifyHonda(rx, rxLen) && rx[2] == 0x72) {
            delay(40);
            size_t initLen = 0;
            uint8_t initRx[32] = {};
            if (klineTxRx(kInit, sizeof kInit, initRx, sizeof initRx, initLen, 350)) {
                klineLogHex("init_rx", initRx, initLen);
            }
            fails_ = 0;
            state_ = KL_RUN;
            lastPollMs_ = 0;
            bus::setLink(Link::Live, "HONDA 4P");
            Serial.println("[kline] Honda 4-pin ECU LOCKED!");
            return;
        }

        state_ = KL_BACKOFF;
        stateMs_ = nowMs;
        bus::setLink(Link::Connecting, "NO MOTO");
        return;
    }

    if (state_ == KL_RUN) {
        if (nowMs - lastPollMs_ < 65) return; // ~15 Hz smooth poll on 10,400 baud
        lastPollMs_ = nowMs;

        uint8_t req[6] = { 0x72, 0x05, 0x71, 0x17, 0x01, 0x00 };
        req[5] = klineHondaChecksum(req, 5);

        uint8_t rx[48] = {};
        size_t rxLen = 0;
        if (!klineTxRx(req, sizeof req, rx, sizeof rx, rxLen, 260) || !klineVerifyHonda(rx, rxLen)) {
            if (rxLen > 0) klineLogHex("bad_17", rx, rxLen);
            if (++fails_ >= 6) {
                Serial.println("[kline] Honda link lost, re-initializing...");
                state_ = KL_BACKOFF;
                stateMs_ = nowMs;
                bus::setLink(Link::Connecting, "MOTO LOST");
            }
            return;
        }

        // Standard Honda K-Line Table 0x17 reply:
        // [0]=0x02 [1]=len [2]=0x71 [3]=0x17 [4]=offset(0x01) [5..]=payload [last]=chk
        if (rxLen >= 16 && rx[2] == 0x71 && rx[3] == 0x17) {
            const uint8_t *d = rx + 5;
            const size_t avail = rxLen - 6; // exclude header(5) + checksum(1)
            fails_ = 0;

            if (avail >= 2) {
                float rpm = (float)((uint16_t)(d[0] << 8) | d[1]);
                if (rpm <= 18000.0f) bus::publish(CH_RPM, rpm);
            }
            if (avail >= 4) {
                float tps = (float)d[3] * 100.0f / 255.0f;
                if (tps <= 100.0f) bus::publish(CH_THROTTLE, tps);
            }
            if (avail >= 6) {
                float ect = (float)d[5] - 40.0f;
                if (ect >= -30.0f && ect <= 180.0f) bus::publish(CH_COOLANT, ect);
            }
            if (avail >= 8) {
                float iat = (float)d[7] - 40.0f;
                if (iat >= -30.0f && iat <= 120.0f) bus::publish(CH_IAT, iat);
            }
            if (avail >= 9) {
                bus::publish(CH_MAP, (float)d[8]);
            }
            if (avail >= 10) {
                float volt = (float)d[9] * 0.1f;
                if (volt >= 5.0f && volt <= 20.0f) bus::publish(CH_VOLTAGE, volt);
            }
            if (avail >= 11) {
                bus::publish(CH_SPEED, (float)d[10]);
            }
            bus::setLink(Link::Live, "HONDA 4P");
        } else {
            klineLogHex("unk_17", rx, rxLen);
        }
        return;
    }

    // KL_BACKOFF: retry every 2 s
    if (nowMs - stateMs_ >= 2000) {
        state_ = KL_INIT_PULSE;
        stateMs_ = nowMs;
    }
}

// Smart Brabus Roadster 2004 (187,500 baud @ 20 Hz, 32 values):
//   Awaiting protocol spec from Tom (TomsGarage.work).
void KlineSource::pollSmart187k(uint32_t nowMs) {
    if (state_ == KL_INIT_PULSE) {
        startUart(187500);
        state_ = KL_BACKOFF;
        stateMs_ = nowMs;
        bus::setLink(Link::Connecting, "187K WAIT");
        return;
    }
    if (nowMs - stateMs_ >= 2000) {
        stateMs_ = nowMs;
    }
}

// Standard ISO 14230 / KWP2000 (10,400 baud) placeholder
void KlineSource::pollStdKwp(uint32_t nowMs) {
    if (state_ == KL_INIT_PULSE) {
        startUart(10400);
        state_ = KL_BACKOFF;
        stateMs_ = nowMs;
        bus::setLink(Link::Connecting, "KWP WAIT");
        return;
    }
    if (nowMs - stateMs_ >= 2000) {
        stateMs_ = nowMs;
    }
}

#else
// Host-test stub (no Arduino UART)
const char *KlineSource::name() const { return "KLINE"; }
void KlineSource::begin() { active_ = true; state_ = KL_IDLE; }
void KlineSource::end() { active_ = false; state_ = KL_IDLE; }
void KlineSource::poll() {}
void KlineSource::startUart(uint32_t) {}
void KlineSource::stopUart() {}
void KlineSource::pollHonda4p(uint32_t) {}
void KlineSource::pollSmart187k(uint32_t) {}
void KlineSource::pollStdKwp(uint32_t) {}
#endif
