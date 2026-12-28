// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "data/gauge_bus.h"
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
#define LOCK()   portENTER_CRITICAL(&mux)
#define UNLOCK() portEXIT_CRITICAL(&mux)
uint32_t bus::nowMs() { return millis(); }
#else  // host preview build
#define LOCK()
#define UNLOCK()
uint32_t g_host_ms = 1;   // the host preview drives time explicitly
uint32_t bus::nowMs() { return g_host_ms; }
#endif

static GaugeSnapshot state = {};
static HvBatteryState hvState = {};
static DpfState dpfState = {};

void bus::publish(Channel ch, float v) {
    if (ch >= CH_COUNT || v != v) return;   // drop NaN
    uint32_t t = nowMs();
    LOCK();
    state.value[ch] = v;
    state.stamp[ch] = t ? t : 1;
    UNLOCK();
}

void bus::setLink(Link l, const char *msg) {
    LOCK();
    state.link = l;
    strncpy(state.linkMsg, msg ? msg : "", sizeof(state.linkMsg) - 1);
    state.linkMsg[sizeof(state.linkMsg) - 1] = 0;
    UNLOCK();
}

void bus::clear() {
    LOCK();
    memset(state.value, 0, sizeof(state.value));
    memset(state.stamp, 0, sizeof(state.stamp));
    state.link = Link::Idle;
    state.linkMsg[0] = 0;
    hvState = HvBatteryState{};
    dpfState = DpfState{};
    UNLOCK();
}

void bus::snapshot(GaugeSnapshot &out) {
    LOCK();
    out = state;
    UNLOCK();
}

void bus::publishHv(const HvBatteryState &st) {
    uint32_t t = nowMs();
    LOCK();
    hvState = st;
    hvState.stamp = t ? t : 1;
    UNLOCK();
}

void bus::hvSnapshot(HvBatteryState &out) {
    LOCK();
    out = hvState;
    UNLOCK();
}

void bus::clearHv() {
    LOCK();
    hvState = HvBatteryState{};
    UNLOCK();
}

void bus::publishDpf(const DpfState &st) {
    uint32_t t = nowMs();
    LOCK();
    dpfState = st;
    dpfState.stamp = t ? t : 1;
    UNLOCK();
}

void bus::dpfSnapshot(DpfState &out) {
    LOCK();
    out = dpfState;
    UNLOCK();
}

void bus::clearDpf() {
    LOCK();
    dpfState = DpfState{};
    UNLOCK();
}

uint32_t bus::ageMs(Channel ch) {
    if (ch >= CH_COUNT) return UINT32_MAX;
    LOCK();
    const uint32_t stamp = state.stamp[ch];
    UNLOCK();
    if (stamp == 0) return UINT32_MAX;
    const uint32_t now = nowMs();
    return now >= stamp ? now - stamp : 0;   // millis() rolled over: nothing meaningful to say
}
