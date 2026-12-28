// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#pragma once
// CYD-OBD — E.D.I.T.H race dash on CYD 2.8" (240x320 portrait panel, rotated to 320x240 landscape), OBD-first gauge.
//
// Hardware (CYD 2.8", ESP32-D0WD-V3, 4MB flash, NO PSRAM — boot reports psram=0KB):
//   - ILI9341 240x320 portrait, SPI (pins from platformio.ini build flags)
//   - XPT2046 resistive touch
//   - micro-SD: this panel has no card, so a log cannot be written to storage — it is kept in
//     the RAM ring (log_tee.h) and read off the LOG page or with "logdump"
//   - Default data source: OBD over a Bluetooth ELM327 (obd=… on serial to target one)
//   - Fallback source: USB serial feed (SerialSource) or SIM mode for bench work

// Bumped per release folder so the boot line and the splash badge say which image
// is actually on a board — the v3.1 zip and a rebuilt v3.1 looked identical before.
// 3.1.5t = the obd task's stack (8192 -> 12288) + the "tasks" watermark command, because
// 3.1.4t rebooted with "A stack overflow in task ..." right after "[obd] page … -> FAILED".
// 3.1.5u = quiet=on (so a panic prints without our log shredding it) + the back-off: that
// first theory was wrong, the crash is an IllegalInstruction on the same task, ~450 B into a
// 12 KB stack — a call through a bad pointer inside the page/SDP loop, not a stack that is
// too small. Slowing that loop down is the fix; the 4 KB stays until the pointer is found.
// 3.1.6f = font_small rebuilt with all 95 printable ASCII. The LOG page prints our own log
// lines, which are full of lowercase and [ ] = , > — the old 49-glyph set had only A-Z,
// digits and h/k/m, so Canvas::text silently skipped the rest and a photo of the screen read
// "h h 53m Z426 (5711704)" for "[touch] held=53ms Z=426 raw=(571,1704)". The ring was fine.
// 3.1.6g = the Fiesta's own 0100 mask applied to what the screen asks for. Its mask is
// BE1F8813 8007A015 40800000 00000000 00000000: no $0B (MAP), no $14/$24 (O2/wideband), no $5C
// (oil) — so the BOOST + AFR DASH cards, the MANIFOLD + OIL TEMP live cells and the O2 cell were
// dead ink, and the telemetry strip printed "OIL: 0°C" from a value that never arrived. The O2
// request moved to $15 (post-cat), which this ECU does answer.
// 3.1.6h = the heartbeat removed from the poll loop. Half of all OBD requests were a duplicate
// SPEED read, so the hot tier (TPS/LOAD/SPEED) really updated every 2 s and the rest tier every
// ~15 s on a bus measured at 111 ms/request — and the "[obd] bus" line never saw those calls, so
// the printed schedule was exactly 2x prettier than the screen. "ข้อมูลมาช้า" was our own scheduler.
// 3.1.6i = AFR back, off the O2 voltage, and the 3.1.6g mask rule undone for it. That change
// trusted one 0100 reply, but two dongles on the same Fiesta gave two different masks ($14 refused
// by one, $44/$46 advertised only by the other), and it moved the O2 request to $15 — the probe
// AFTER the catalytic converter, whose voltage says nothing about the mixture the engine burned.
// So: $14 again, AFR = obdAfrFromNarrowband(volts) and the card reads "AFR~", which is honest
// about being a curve off a switching sensor. The wideband request ($24) is deleted, not demoted:
// this car has no wide-range sensor, so the only thing that could answer $24 is a clone making it
// up — and a fake answer would win the derivation and strip the "~" off. The mask no longer vets
// $14 either; the ECU's own NO DATA count does (three tries per link-up, then it stops asking).
// 3.1.6j = DASH layout only, no data-path change. The header row is deleted: the shift bar sits on
// the top edge at the same 24/12 px it had before, the 14 px the header burned now belongs to the
// rpm, which is drawn at 28 px (the hero number's own face, so revs and speed read at one size),
// and "CANDY 6500" — theme name plus shift point, setup trivia — is gone. The link status keeps
// its words and moves to the bottom-right corner of the nav band, the one area of this page nothing
// else claims; NO ECU / BT LOST / SIM DATA still have to be readable while an adapter is being
// debugged. The big faces carry 0-9 only, so the reading is "4820" and not "4,820".
// 3.1.6k = that rpm number one size down, and the PEAK text off the page. 28 px filled the whole
// row and competed with the hero; font_rpm is the same BarlowCondensed-Black face at 32 px
// (23 rows of ink instead of 28), so the revs stop being the loudest thing twice on one screen.
// The row went back to baseline 48 and the hero/cards to their old rows 50/118, which is the
// seam geometry 3.1.6i and earlier already proved on the panel. "PEAK 6480" is deleted: the
// peak-hold notch in the bottom bezel of the bar carries the same reading with no text row.
// 3.1.6l = ELM327 init only, the layout is untouched. The black clone links over Bluetooth in
// 66 ms and answers the phone apps fine, but died here at ATE0: two of our own habits were in
// the way. (1) elm() kept the echo of the typed command glued to the front of the reply, so the
// clone's "ATE0OK" read as a string without "OK". (2) init demanded that literal "OK" inside
// 800 ms, and a slow clone is still typing when that window closes. Now the echo is stripped,
// the '>' prompt is the proof a command was accepted ("OK" missing is logged, not fatal), and
// the setup lines get 2-3 s instead of 800 ms — a window only ever costs time at connect, never
// in the polling cadence. Every AT reply also prints its byte count and elapsed time, so the
// next "ช้า/ไม่ครบ" report says whether the adapter was late or never answered at all.
// 3.1.6m = push (SPI) only, the layout is untouched. Measured on the bench: compose is
// ~9.4 ms/frame and push is ~34 ms, and a DASH frame sends a whole screen while five of its
// seven rects are chrome that did not change. Each rect is now hashed (FNV-1a over the
// composed pixels) and skipped when it matches what was last pushed for that rect. Compose
// still runs every frame because the strip buffer is shared and holds no memory of the
// panel; the cache is invalidated on page change and rect-layout change, and a page with
// more rects than MAX_PUSH_RECTS simply stops using it. The [ui] line gained hash= and
// skip=kpx so the trade is visible rather than assumed.
// 3.1.6n = the startup reveal, rect by rect. The boot loop used to send a whole screen
// (76,800 px = 22 ms measured) for every one of ~300 frames to animate a ring, and its
// rect table came from an older layout, so the sweep cut the moving numbers in half — the
// same tear 3.1.6j fixed on the live page, still there at boot. PageDash now owns both
// halves of that decision: bootRects() says which regions can differ from what the panel
// holds at this instant and drawBoot() puts exactly that ink in them, one rect per widget
// (a tall rect goes up in bands from its own top edge, all composed from the same frame,
// so a seam is at most a sub-pixel jog). Mean frame 9.0 ms instead of 22.2, and the
// instrument self-test is now a sweep that proves one gauge at a time: up, back down, and
// a tick inside that gauge's own rect. A panel with no usable stored calibration is then
// asked for four corner taps — the wizard's own points and arithmetic — and the fit is
// scored in pixels and saved, so a board out of the bag calibrates itself without a serial
// console. Then a result card says what is proven (SCREEN BACKLIGHT TOUCH NVS HEAP) and
// what cannot be answered yet: BT and LINK stay as dots, because the radio is not switched
// on until after the reveal. Normal boot: 3.79 s + 0.6 s card.
// 3.1.6o = four new palettes, appended as THEMES index 10..13 (THEME_COUNT 10 -> 14):
// GT-END (carbon + gold), CYBER (cyan on near-black blue), SYNTH (magenta + violet) and
// GT (silver HUD). Appending is the rule, not a style choice — an index already stored in NVS
// has to keep naming the same row, so a board that was on CANDY (9) wakes up on CANDY (9).
// The table is const and lives in flash: 48 B per row, RAM untouched.
// 3.1.6p = the bottom DASH strip rebuilt. Out: IAT (the AIR IN card already shows it) and OIL
// (a bike ECU has no $5C, so that field read "--" every second of every ride). In: uptime since
// boot, from bus::nowMs() -- millis() on the board, no clock chip and no SNTP -- printed as
// UP: mm:ss and widened to h:mm:ss past 100 minutes, plus $46 ambient air temperature as
// OUT: nn°C, gated on the same slow-data staleness the DIAG page uses so a cold read shows "--"
// instead of a number nobody asked for. Consequence measured in advance: mm:ss changes every
// second, so the 316x26 strip rect re-pushes at 1 Hz on top of whatever else moved. The boot
// reveal prints the real uptime too, which is the cheapest on-device proof of the formatter.
// 3.1.6q = LOG is no longer a swipe page. kTopPages 5 -> 4, so the dots row and the learned
// swipe order shrink to DASH / ALL PIDs / DTC / SETTINGS, and the viewer opens from the fourth
// action-band button in SETTINGS ("VIEW LOG"). It is a mode of SETTINGS, not a fifth tab:
// activePage stays 3 and only currentPage points at pageLog, so the alert overlay, the DTC
// button guard and the hash-cache page key all keep their meaning. A tap on the nav band or any
// swipe closes it back to SETTINGS.
// 3.1.6r = the boot ring is gone. Section 1 of the reveal now draws the wordmark at 44 px
// (fonts/font_logo.h, Barlow Condensed Black, 6 glyphs / 3,033 bytes) as a chroma lock: a red
// and a green copy start 6 px either side of centre and are pulled into the white one over
// 450 ms, hold, then lerp to the background. The stage rect shrinks from the ring's
// 16,600 px/frame to 6,308, and it closes at 1180 ms -- before the hero card opens -- because
// the card's rect overlaps the wordmark's first letter and two boot rects may not paint the
// same pixel in one frame.
// 3.1.6s = the row-0 card slide no longer freezes. The row-0 stage rect closed at 1820 ms but
// the third card (row 0, right column) starts its 350 ms slide at 1690 ms, so the last 220 ms
// of that slide had no push window and the card sat still until the whole-screen pass at
// 2600 ms. The stage now closes at 2040 ms, which is where that card's easing lands; row 1 was
// already right at 2260 ms for the fourth card.
// 3.1.6u = no more white flash at power-on. The CYD backlight pin (TFT_BL 21, platformio.ini)
// floats through reset, so the LEDs light while the ILI9341 GRAM is still uninitialised and the
// panel reads white through the whole ROM bootloader plus our own Log/NVS start-up. setup() now
// drives that pin low as its first act and only raises it after fillScreen(TFT_BLACK), so the
// panel is dark until there is black on it. The boot line prints tft=<ms>: millis() at that
// first black frame, which is how long the panel was allowed to stay blank.
// 3.1.6v = the coach (src/data/coach.cpp). It reads the coolant history the poll already gives us
// and says one sentence of at most 19 characters in the free middle of the DASH telemetry strip
// (x 87..226 — "UP:" and "VBAT:" keep their own columns). It stays on the strip while its reason is
// still being refreshed — a $05 poll within the last 35 s — and fades 8 s after that, so it cannot
// blank in the gap between two rest-slot answers. The sentences are WATER RISING / DOWN nC/MIN
// over a window of at
// least 60 s, WATER NEAR ALERT when the temperature is within 10 °C of the rider's own alert and
// still climbing, WATER PLATEAU near the warn line when it has stopped climbing, WATER NO DATA when
// the link says Live but $05 has not answered for 90 s (that one holds while the silence holds).
// No popup is added and none is changed — the alert overlay stays the one place that occludes the
// cards, because it means "act now". Each sentence also lands in the log ring as "[coach] ..."
// only when the decision changes — a fade to blank writes no line, because the 96-line ring is the
// session record and time passing is not an event — so the LOG page and logsave carry the trend
// after the session. This is a rule, not a model: the board has no PSRAM and 130 KB of free heap,
// and the trend is deliberately read from the last ~2 minutes because the coolant PID rides the
// rest slot (~14-35 s per request).
// 3.1.6w = P0420 goes quiet on the DTC page. It cannot be deleted one code at a time — mode $04
// wipes every code, every freeze frame and every readiness monitor together, and the readiness
// reset is the part that costs the rider an emissions re-test — so this is a display decision:
// the code is still in the list (dimmed, tagged "quiet"), still lands in the log ring as
// "[dtc] P0420 (quiet)", and only the colour, the status line ("%d code(s), %d quiet") and the
// CLEAR button's red state change. CLEAR itself is still one tap away and still means what it did.
// 3.1.6x = the coach is out. Its lead time was the whole claim and the poll will not pay for it:
// $05 rides the rest slot (14-35 s), so a fast failure jumps from normal to alert inside one sample
// and says nothing, while a slow climb is the case that already has the WATER card and the popup.
// It also held the only free width on the DASH strip, which the session/fuel ideas need. The files
// move to tools/coach/ (6-sample ring + wrap-safe compare is the reusable part), nothing else moves
// and the strip draws OUT: again in the middle.
// 3.1.6y = SPECTRUM, theme 14. A navy plate with a green/cyan/amber/red card ramp, sampled off a
// real colour dash rather than guessed. It needed one structural change: MULTI_CARD was shared by
// every multi-hue theme and its fourth slot is pink, so card hues are now a per-theme list the row
// may carry (cardHue, appended last so the 14 older rows still get NULL and fall back). CANDY is
// unchanged. The boost card's digit stays yellow — that colour is picked per channel in page_dash,
// not by the theme, and changing it is a separate decision.
// 4.0.0 = v4 fork (Ford Fiesta Mk7 1.5 IB5 + CYD 2.8"):
//   - DASH layout A (REFINED): big gear readout in the hero card under speed, mini progress
//     bars on all configurable cards, Fiesta IB5 5-speed gear ratios.
//   - Alert W2: non-occluding top alert banner (replaces shift bar at y=0..24) with tap-to-mute.
//   - Settings S2: 4th sub-page AUX with interactive auto-brightness curve (GPIO34 LDR) +
//     buzzer mode/test controls (GPIO26 speaker amp / GPIO27 piezo).
//   - Refactored architecture + expanded native unit test suite.
// 4.1.0-nicemcu-gold = Golden baseline for NiceMCU 2.8" (ST7789 + CST816D + R21 LDR) & CYD 2.8":
//   - 40 MHz HSPI double-buffered DMA (16x15 strips) + 1:1 smooth touch swipe + compact 2-span Dual-Ring LUT.
//   - Core hardening: thread-safe Core 0->1 DtcMailbox, single-owner OBD/AUTO-SIM/SIM state machine with
//     background OBD hunt & auto-handback, adaptive Crank-Watch / Drag-Burst OBD scheduler.
//   - Unified AnomalyAI alerts anchored to user SETUP limits (non-occluding bottom banner + red edge glow).
//   - 0-100 km/h Drag Timer + Min Crank Voltage + NVS Service Tracker (MK_SUB_SERVICE).
//   - Onboard R21 LDR (GPIO34) Auto-Brightness: ADC_0db + 8-sample trimmed EMA + Gamma-2.2 PWM + AUTO:OFF/BL/DAY.
// 4.2.0-mochi-gold = Mochi Buddy + Diffused Alert Glow + Setup Ergonomics:
//   - 7th swipe page MK_PAGE_MOCHI (Mochi Classic with 6 live car/sensor moods, touch petting, hearts, R21 sleepy Zzz).
//   - IDLE PET auto-switch (PET:ON/OFF in SETUP -> DISPLAY): slides DASH -> MOCHI after 10s stopped, returns on drive/alert.
//   - Diffused 18px breathing red vignette glow on AI_CRITICAL; alerts scoped strictly to main DASH page.
//   - Capacitive-friendly SETUP layout: < Theme Name > stepper + wider EDIT button + 12px gap below DISPLAY/VEHICLE tabs.
// 4.2.1-mochi-gold = GEAR Picker Option + Real-Car Touch Ergonomics:
//   - Added MKP_GEAR (16th parameter filling the 4x4 card picker): displays 'N' at 0, '1'..'6' in gear, red shift warning.
//   - Zero-gap nearest-cell snapping in 4x4 Card Picker + contiguous DASH card hitboxes + finger-roll tap recovery (<28px/<350ms).
// 4.3.0-cag-gold = Exact CAG / Defi ZD Dual-Ring Gauge + Opening Ceremony + Sub-Pixel Sharpening:
//   - Exact CAG Dual-Ring layout: 0..6 x1000/RPM thick outer bar with dark tip cut, inner 0..60 scale with 12 inward ticks,
//     7-hexagon SDF flower cluster, slanted EDITH crest, and double-bezel 4-row curved right wing with curve-following margins.
//   - True CAG Opening Ceremony in drawBoot Phase 2 for RING mode + single-pass morphological Canvas::textOutline & inner-seam AA.
// 4.3.1-cag-diesel = Selectable Diesel/Petrol RPM Scale (5K / 6K / 8K) + 2000..7500 Shift RPM:
//   - Added 5K / 6K / 8K selector in SETUP -> DISPLAY (DRIVE row, NVS "rpmmax"): scales RING dial (0..5/6/8),
//     CLASSIC shift bar (250 RPM/seg at 5K), GRAPH, and BOOT ceremony sweep; unlocks SHIFT slider down to 2000 RPM.
// 4.3.2-cyd-gold = AI Eco/Trip/Auto-Gear + Fixed RPM Colors + Peak Hold + Seamless Inner Ring:
//   - AnomalyAI: Eco/Driving Style score (0-100%), Trip Summary tracker + auto-stop toast, online AI Auto-Gear clustering.
//   - Fixed CAG & Classic RPM bar colors (independent of theme), Peak Hold marker on CAG ring, zero-gap inner ring bound to Speed.
#define CYD_OBD_VERSION "4.3.2-cyd-gold"

// --- XPT2046 touch ---------------------------------------------------------
#define TOUCH_CS   33
#define TOUCH_CLK  25
#define TOUCH_DIN  32
#define TOUCH_DOUT 39
#ifndef TOUCH_Z_MIN
#define TOUCH_Z_MIN 12
#endif
// ^ measured on this panel: a normal light tap reads Z1 ~10-15, a firm press ~40-80.
// 40 threw away most real taps ("touch barely works"); rail-pinch checks still reject noise.

// Boot tap step: a panel with no usable stored calibration asks for four corner presses
// before the dash is expected to answer a tap. How long each box waits before it is
// written off as missed (see PageDash::drawBootTouch and dashBoot in main.cpp).
#define BOOT_TAP_MS 3000

// --- OBD over Bluetooth (ELM327) -------------------------------------------
// Several dongles can end up on this dash: the bike's iCar Pro (advertises as "OBDII",
// 00:10:CC:4F:36:03, pairs with 1234), a shop V-Link, a borrowed Konnwei at a track day.
// The panel remembers the last four adapters it actually linked with — MAC, the PIN that
// opened it, and the Bluetooth name — and works down that list before it spends 10 s on a
// scan, so swapping adapters costs one short page attempt instead of a reflash.
// OBD_BT_MAC stays empty on purpose: pinning one MAC is what stalls a boot when that
// particular dongle is at home. To force a specific one, type  obd=AA:BB:CC:DD:EE:FF  on
// the serial console — it goes to the front of the list and is saved there.
#define OBD_BT_PIN         "1234"           // default pairing PIN tried first (clones: 1234/0000/6789/1111)
#define OBD_BT_MAC         ""               // "" = scan for the best OBD-named device
#define OBD_BT_NAME        "ELM327"
#define OBD_CMD_TIMEOUT_MS 600
#define HV_CURRENT_SIGN    (-1)                 // negative = charging / regen

// --- Passive K-Line tap (monitor only, kline_monitor.cpp) ---------------------
// The dash only LISTENS on the single-wire diagnostic bus while a tuner box drives
// it. RX goes to the spare CYD pin below (opto / MC33416 receiver output, common
// GND — never the raw K-Line, which swings to battery voltage).
#define KLINE_RX_PIN          22      // ESP32 GPIO22: not used by TFT, SD, touch or USB serial
#define KLINE_BAUD_DEFAULT    10400   // Honda HDS / KWP2000 single-wire bit rate
#define KLINE_INVERT_DEFAULT  false   // false = idle-high receiver; kl=on then klinv=on to flip
#define KLINE_GAP_US          25000   // ~26 byte-times of silence closes a frame
#define KLINE_MAX_FRAME       64      // longest frame kept (HDS table replies are 19-35 B)

// --- Gauge defaults ----------------------------------------------------------
#define RPM_SCALE_DEFAULT     8000   // top of the rpm scale
#define SHIFT_POINT_DEFAULT   6200   // shift light fires here
#define ZONE_GREEN_MAX        55     // % of rpm scale where the green zone ends
#define ZONE_YELLOW_MAX       70     // % where the yellow zone ends and red starts
#define SLOT_COUNT            20
#define THEME_LIME            0
#define THEME_ICE             1
#define THEME_AMBER           2
#define THEME_RACE            3      // pure black, high-contrast race-dash palette
#define THEME_CUSTOM          4      // user picks the accent/border color (Settings > COLOR)
#define THEME_DEFAULT         THEME_CUSTOM
#define SHIFT_FLASH_DEFAULT   1      // flash the whole bar at the shift point

// --- Shift bar style (Settings > RIDE > BAR STYLE) ----------------------------
// Same 24 px band, three ways to fill it. Everything else (zones, shift notch,
// peak notch, the 4 Hz shift flash) behaves identically across styles.
#define BAR_STYLE_SEGMENTS    0      // 20 LED blocks, 5 % of the scale each
#define BAR_STYLE_STEPPED     1      // continuous run cut every 1,000 rpm
#define BAR_STYLE_BULBS       2      // 12 round lamps
#define BAR_STYLE_COUNT       3
#define BAR_STYLE_DEFAULT     BAR_STYLE_SEGMENTS

// --- Data freshness ----------------------------------------------------------
// Tiers exist because the ELM327 round-robin is slow, not because the ECU is. The cycle is 6
// requests (3 RPM + 2 hot + 1 rest, see kHot/kRest in obd_source.cpp), so:
//   hot:   3 channels (throttle/load/speed) share 2 slots -> one value every 9 requests
//   rest:  up to 23 channels, 1 per cycle                -> one value every 138 requests
// The request time is the unknown, and it is ~100 ms on a clone over CAN but 250-400 ms on
// K-Line/KWP2000 — which is why the gates below are the worst measured case, not a round number:
// hot: the gate must clear the *staggered* gap, not the average — one gap in three is 10
//      requests = 4.0 s on the worst link, so 5 s. rest: 138x400 = 55.2 s, so 60 s.
// The [obd] bus … ms/req line on a real car replaces
// this maths; tighten only after it says so. A limit below the refresh period does not show
// "old data", it shows the cell blinking between the number and "--".
#define DATA_STALE_MS         1500   // serial link liveness (serial_source.cpp)
#define DATA_STALE_FAST_MS    5000   // rpm/speed/gear/throttle/load (hot tier)
#define DATA_STALE_SLOW_MS   60000   // map/maf/timing/pedal/coolant/oil/iat/volts/trims/O2/lambda/AFR/fuel/egr/baro/ambient

// --- Panel push buffer --------------------------------------------------------
// One static buffer composes every rect the panel is fed (see Page::pushRects), so it
// caps how tall a rect may be. 46 rows of 320 px = 29 KB, which is what lets the DASH
// push its hero card and each card row in a single piece instead of splitting a moving
// digit across two pushes. Raised from 32 rows (20 KB) for that reason - board RAM has
// room, but check it with `mem` after `obd=on`: the Bluetooth controller lives here too.
#define PUSH_BUF_ROWS 46

// Ceiling for the per-rect "already on screen" hash cache in the frame loop. The
// widest pushRects() table is the default 8-strip page, so 8 covers every page;
// a page that ever returns more simply stops using the cache (correct, just slower).
#define MAX_PUSH_RECTS 8

// --- Hero-card glow ------------------------------------------------
// The hero card (the big SPEED/RPM one) washes its background toward red when the
// engine is in the red part of the bar or the bike is over the rider's set speed.
// It is a peripheral-vision cue, not an alarm: nothing moves and no digit is ever hidden,
// only the card fill changes, drawn inside the hero's own push rect so it cannot open a
// new tearing seam. 0 km/h turns the speed half off.
#define SPEED_GLOW_DEFAULT  120        // km/h
#define SPEED_GLOW_MIN        0        // 0 = speed never triggers the glow
#define SPEED_GLOW_MAX      200        // km/h
#define SPEED_GLOW_STEP      10        // one Settings tap
// One fixed crimson for every theme, NOT t.red. Measured with C:\tmp\sweep_glow_alpha.py:
// six themes ship a pastel red (0xf87171 .. 0xff5d73) whose green and blue channels lift the
// whole card when blended, which takes the small labels below 3:1 already at 40..65/255;
// the same depth with 0xff2222 stays readable to 110/255 on those themes and is bit-identical
// on RACE, which already uses this red.
#define GLOW_RED          0xff2222
// blend565() alpha into the theme's panel colour. 46/255 = the ~18 % wash the mockup was
// picked from; 88/255 only while at or over the shift point. At that depth a mid-tone ink
// (the yellow/red RPM number, the grey labels) sits within 3:1 of the wash on every theme,
// so while the card glows every ink inside it is drawn with the theme's "bright" instead:
// the number changes colour, it never disappears. Proof: C:\tmp\check_glow_colors.py.
#define GLOW_WASH_A           46
#define GLOW_WASH_MAX_A       88

// --- Coolant thresholds: two tiers -------------------------------
// 1) WARN on the DATA card at coolantWarnC (a soft highlight, no popup).
// 2) Popup alert at coolantAlertC (the critical threshold). Both are adjustable
//    in Settings, and WARN must stay <= ALERT.
#define COOLANT_WARN_DEFAULT  120      // °C; soft warning shown on the card
#define COOLANT_ALERT_DEFAULT 130      // °C; the critical alert that pops up
#define COOLANT_WARN_MIN      110      // °C
#define COOLANT_WARN_MAX      145      // °C
#define COOLANT_ALERT_MIN     115      // °C (must be >= COOLANT_WARN_MIN, and < ALERT)
#define COOLANT_ALERT_MAX     145      // °C
// The popup clears this many degrees under the alert the rider set. Using the
// global minimum instead meant a 145 °C setting stayed latched down to 115 °C.
#define COOLANT_CLEAR_HYST     10      // °C

// --- Battery popup -------------------------------------------------------------
// 12.0 V is the at-rest voltage, not the charging floor: one 12.0 V trip while
// cranking popped LOW BATTERY on every start. Latch lower, clear higher, and
// only after the dip lasts BATTERY_ALERT_HOLD_MS.
#define BATTERY_ALERT_V        11.8f   // V; latch below this ...
#define BATTERY_CLEAR_V        12.6f   // V; ... clear at or above this
#define BATTERY_ALERT_HOLD_MS  2000    // ms a dip must last before the popup latches

// Generic gasoline AFR display bands (not a tuning/safety target).
// Richer than 12:1 = red; 12..15.5:1 = green; leaner than 15.5:1 = blue.
// The lean edge used to be 14.0, which sat *inside* the closed-loop dither: an ECU
// holding λ 0.95..1.05 (AFR 14.0..15.4) repainted the cell green/blue on every slow
// refresh, so stoich — the most normal number on the bus — looked like a fault.
#define AFR_STOICH            14.7f   // gasoline; AFR = lambda × this. E85 is ~9.0 — change
                                      // it here, it is not a Settings value on purpose.
#define AFR_RICH_MAX          12.0f
#define AFR_LEAN_MIN          15.5f

// --- Navigation --------------------------------------------------------------
// The tab bar is gone: pages are swiped horizontally, a long hold jumps home.
#define SWIPE_MIN_DX          60     // px of horizontal drag that counts as a page swipe
#define PAGE_HOLD_HOME_MS     1500   // press and hold anywhere -> back to the DASH page

// --- Gear estimation (Ford Fiesta Mk7 1.5 Ti-VCT + IB5 5-speed manual) --------
// Gear ratios 1st-5th: 3.583 / 1.926 / 1.281 / 0.951 / 0.756
// Final drive: 4.067 · Primary reduction: 1.0 (automotive gearbox, crank = input shaft)
// Tire: 195/50 R15 -> OD ~576 mm, C ~ 1.810 m
#define GEAR_COUNT            5
#define GEAR_RATIOS           { 3.583f, 1.926f, 1.281f, 0.951f, 0.756f }
#define PRIMARY_REDUCTION     1.000f
#define FINAL_DRIVE_RATIO     4.067f
#define TIRE_CIRC_M           1.810f
#define GEAR_EST_TOLERANCE    0.18f    // 18 % rpm match tolerance
#define PEAK_HOLD_MS          4000     // how long the peak notch lingers after rpm falls

// --- Auto-brightness (onboard LDR on GPIO34) & Buzzer (SPEAK JST GPIO26) -----
#define LDR_PIN               34       // analog input-only pin (CYD & NiceMCU R21)
#if defined(BOARD_NICEMCU28)
// NiceMCU_32S_dev2.0 R21 (GT36516 + high-ohm divider): ADC_0db (~0..1.0V FS)
// provides 3x finer cabin-light resolution and saturates cleanly at 4095 in pitch dark.
#define LDR_USE_0DB           1
#define LDR_DARK_RAW          1800     // finger/night dark raw ADC at 0dB
#define LDR_BRIGHT_RAW        5        // room/daylight raw ADC at 0dB
#else
#define LDR_USE_0DB           0
#define LDR_DARK_RAW          3200     // typical CYD LDR raw ADC in dark (11dB)
#define LDR_BRIGHT_RAW        400      // typical raw ADC in bright sunlight (11dB)
#endif
#define AUTO_BRIGHT_DEFAULT   1        // 0 = manual, 1 = auto backlight
#define AUTO_BRIGHT_MIN_DEF   18       // % minimum backlight in dark
#define AUTO_BRIGHT_MAX_DEF   100      // % maximum backlight in sun

#define BUZZER_PIN            26       // onboard SC8002B speaker amp input (JST "SPEAK")
#define BUZZER_MODE_OFF       0
#define BUZZER_MODE_ALERT     1        // beep on coolant/battery alert + warn entry
#define BUZZER_MODE_ALL       2        // alert + warn + shift-point chirp
#define BUZZER_MODE_COUNT     3
#define BUZZER_MODE_DEFAULT   BUZZER_MODE_ALL
#define BUZZER_MUTE_MS        300000   // tap top alert banner -> mute buzzer for 5 minutes

// --- Touch calibration (XPT2046 raw range) -----------------------------------
// Factory fallback only: the on-panel wizard (SETTINGS -> SCREEN CAL, or "cal"
// on USB serial) overwrites these from NVS, so re-calibrating never needs a flash.
// Measured on this panel 2026-10-30 with the 4-corner wizard.
#define TOUCH_CAL_X_MIN       96
#define TOUCH_CAL_X_MAX       3837
#define TOUCH_CAL_Y_MIN       70
#define TOUCH_CAL_Y_MAX       3572
#define CAL_TIMEOUT_MS        10000    // no touch for this long -> leave the wizard, keep the old cal

// --- Session accounting -------------------------------------------------------
// Peaks are per run, not per screen: switching pages keeps them, a long silence
// (ignition off, adapter unplugged) starts a new run, and the DATA page has a
// manual reset for between stints at the track.
#define SESSION_IDLE_RESET_MS 60000    // rpm silent this long -> clear session peaks

// --- Data source ---------------------------------------------------------------
// The ELM327 is tried first, every boot. If it never reaches "live" the dash
// starts the bench simulator instead of sitting on dashes: a dead panel at a
// track day is worse than an honest "SIM DATA" header. Never saved, so the next
// boot still looks for the real adapter before falling back.
#define SIM_AUTO_MIN_MS       10000    // no auto-switch before this: bond + connect needs seconds
#define SIM_AUTO_MAX_MS       30000    // hard cap — not live by now, show SIM anyway
#define SIM_HUNT_PERIOD_MS    15000    // auto-SIM keeps hunting: one short scan this often,
                                       // otherwise a dongle that wakes late is lost until reboot

// --- Persisted settings -------------------------------------------------------
#define SETTINGS_NVS_NS       "dash_cfg"
#define SETTINGS_SAVE_MS      2000     // flush this long after the last change: one write per burst
#define BRIGHTNESS_DEFAULT    80       // % — DATA SOURCE (SIM) is deliberately never saved
