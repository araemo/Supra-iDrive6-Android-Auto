// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
// Host test: car/mute_pause.hpp together with the real car/source_tracker.hpp. Tables, levels and times (ms) marked
// "car" are from the F30's MOST logs (2026-12-09 .. 12-20).
#include "car/mute_pause.hpp"
#include <stdio.h>

using nbt::SourceTracker;
using namespace nbt::car;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

typedef MutePause MP;

static const uint8_t kAa[]        = {0,0, 0x01,0xc1,0, 0x01,0xd0,0};
static const uint8_t kMute1[]     = {0,0, 0x00,0x08,0, 0x01,0xc1,0, 0x01,0xd0,0};
static const uint8_t kMute2[]     = {0,0, 0x00,0x08,0, 0x01,0xc1,0, 0x01,0xd0,1};
static const uint8_t kUnmute1[]   = {0,0, 0x01,0xc1,0, 0x01,0xd0,1};
static const uint8_t kCall1[]     = {0,0, 0x01,0xc1,0, 0x01,0xd0,5};
static const uint8_t kCall2[]     = {0,0, 0x00,0x90,0, 0x01,0xc1,0, 0x01,0xd0,5};
static const uint8_t kShut1[]     = {0,0, 0x00,0x12,0, 0x01,0xd0,0};
static const uint8_t kShut2[]     = {0,0, 0x00,0x12,0, 0x01,0xd0,1};
static const uint8_t kMuteOnly[]  = {0,0, 0x00,0x08,0, 0x01,0xc1,0};   // made up: our route released while muted
static const uint8_t kIdle[]      = {0,0, 0x01,0xc1,0};                // made up: the same, unmuted
static const uint8_t kOther[]     = {0,0, 0x01,0xc1,0, 0x01,0x50,0};   // made up ConnId: another source

struct Car {
    SourceTracker src;
    MP m;
    bool playing, eligible;
    Car(uint32_t hold = 250, bool resume = true) : src(0x1d0), m(hold, resume), playing(true), eligible(true) {}
    MP::Now now(uint32_t t) { return MP::Now(t, eligible, !src.haveSignal() || src.owned(), playing); }
    MP::Action table(uint32_t t, const uint8_t* p, size_t n) {
        src.onC03(p, n, false);
        return m.onTable(p, n, src.mediaConn(), now(t));
    }
    MP::Action level(uint32_t t, int l, int type = 0) { return m.onLevel(l, type, now(t)); }
    MP::Action tick(uint32_t t) { return m.tick(now(t)); }
};
#define TABLE(t, a) table(t, a, sizeof(a))

static void decode() {
    const uint8_t idle[] = {0,0,0,1}, down[] = {0,0,1,1}, up[] = {0,0,2,1};   // car, 401
    const uint8_t kdown[] = {1,3}, kup[] = {2,1}, kstop[] = {0,0};            // car, C01
    CHECK(volumeStep(0x401, idle, 4) == kStepNone);
    CHECK(volumeStep(0x401, down, 4) == kStepDown);
    CHECK(volumeStep(0x401, up, 4) == kStepUp);
    CHECK(volumeStep(0xC01, down, 4) == kStepDown);
    CHECK(volumeStep(0xC01, kdown, 2) == kStepDown);
    CHECK(volumeStep(0xC01, kup, 2) == kStepUp);
    CHECK(volumeStep(0xC01, kstop, 2) == kStepNone);
    CHECK(volumeStep(0xC04, kdown, 1) == kStepNone);
    CHECK(volumeStep(0x401, NULL, 0) == kStepNone);
}

// Muted at 176330, as on the car, and the phone paused.
static void mute(Car& c) {
    c.level(161685, 37);
    CHECK(c.TABLE(162001, kAa) == MP::kNone);
    CHECK(c.TABLE(176330, kMute1) == MP::kPause);
    CHECK(c.m.why() == MP::kMuted);
    CHECK(c.level(176375, 0) == MP::kNone);
    CHECK(c.TABLE(176389, kMute2) == MP::kNone);
    c.playing = false;
    CHECK(c.tick(177000) == MP::kNone);
}

static void muteAndUnmute() {   // car, whole sequence
    Car c;
    mute(c);
    CHECK(c.TABLE(185525, kUnmute1) == MP::kNone);   // still at 0 and suspended
    CHECK(c.level(185545, 37) == MP::kNone);         // still suspended
    CHECK(c.TABLE(185805, kAa) == MP::kPlay);
    CHECK(c.m.why() == MP::kUnmuted);
    CHECK(!c.m.pausedByUs());
    CHECK(c.tick(186000) == MP::kNone);
}

static void unmuteByTurningUp() {   // car 2026-12-15: 0x008 goes with the first notch up, level 1
    Car c;
    mute(c);
    c.m.onStep(kStepUp, 190000);
    CHECK(c.level(190016, 1) == MP::kNone);
    CHECK(c.TABLE(190017, kUnmute1) == MP::kNone);
    CHECK(c.TABLE(190300, kAa) == MP::kPlay);
}

static void noResume() {
    Car c(250, false);
    mute(c);
    c.TABLE(185525, kUnmute1);
    c.level(185545, 37);
    CHECK(c.TABLE(185805, kAa) == MP::kNone);
    CHECK(c.m.why() == MP::kNoResume);
    CHECK(c.tick(190000) == MP::kNone);
}

static void otherSourceWhileMuted() {   // must not start the phone under the radio, nor later back on AA
    Car c;
    mute(c);
    CHECK(c.TABLE(180000, kUnmute1) == MP::kNone);
    CHECK(c.TABLE(180100, kOther) == MP::kNone);
    CHECK(c.level(180200, 37) == MP::kNone);
    CHECK(c.tick(182000) == MP::kNone);
    CHECK(c.m.pausedByUs());
    CHECK(c.tick(182100) == MP::kNone);
    CHECK(c.m.why() == MP::kSourceLost);
    CHECK(c.TABLE(190000, kAa) == MP::kNone);
    CHECK(c.tick(195000) == MP::kNone);
}

static void droppedDuringPrompt() {   // car 2026-12-09: our connection gone for 0.9 s next to our own prompt (0x058)
    static const uint8_t p1[] = {0,0, 0x00,0x58,0, 0x01,0xc1,0, 0x01,0xd0,0};
    static const uint8_t p2[] = {0,0, 0x00,0x58,0, 0x01,0xc1,0};
    Car c;
    c.TABLE(500000, kAa);
    c.level(548900, 1);
    c.m.onStep(kStepDown, 549000);
    c.level(549041, 0);
    CHECK(c.tick(549300) == MP::kPause);
    c.playing = false;
    CHECK(c.TABLE(570135, p1) == MP::kNone);
    CHECK(c.TABLE(571930, p2) == MP::kNone);
    CHECK(c.tick(572180) == MP::kNone);
    CHECK(c.TABLE(572802, p1) == MP::kNone);
    CHECK(c.TABLE(573431, kAa) == MP::kNone);
    CHECK(c.m.pausedByUs());
    CHECK(c.level(580000, 1) == MP::kPlay);
}

static void muteOnOtherSource() {   // the phone may still report playing: not ours to pause
    Car c;
    c.TABLE(1000, kAa);
    c.TABLE(2000, kOther);
    static const uint8_t m[] = {0,0, 0x00,0x08,0, 0x01,0xc1,0, 0x01,0x50,1};
    CHECK(c.TABLE(3000, m) == MP::kNone);
    CHECK(c.tick(3250) == MP::kNone);
    c.m.onStep(kStepDown, 9000);
    c.level(9020, 0);
    CHECK(c.tick(9500) == MP::kNone);
}

static void routeReleasedWhileMuted() {   // a mute longer than NBT_BROWSER_IDLE_S
    Car c;
    mute(c);
    c.src.noteReleasedByUs();
    CHECK(c.TABLE(187000, kMuteOnly) == MP::kNone);
    CHECK(c.m.pausedByUs());
    CHECK(c.TABLE(240000, kIdle) == MP::kNone);
    CHECK(c.level(240020, 37) == MP::kNone);
    CHECK(c.tick(240500) == MP::kNone);
    CHECK(c.tick(241100) == MP::kPlay);
}

static void callWhileMuted() {   // unmuted by the call: wait until our connection is audible again
    Car c;
    mute(c);
    CHECK(c.TABLE(180000, kCall2) == MP::kNone);
    CHECK(c.level(180050, 37) == MP::kNone);
    CHECK(c.tick(200000) == MP::kNone);
    CHECK(c.TABLE(210000, kAa) == MP::kPlay);
}

static void turnedToZero() {   // car: knob down, 1, 0, stop; then up
    Car c;
    c.TABLE(162001, kAa);
    c.level(199441, 3);
    c.m.onStep(kStepDown, 199524);
    CHECK(c.level(199542, 1) == MP::kNone);
    CHECK(c.level(199645, 0) == MP::kNone);
    CHECK(c.tick(199750) == MP::kNone);
    CHECK(c.tick(200000) == MP::kPause);
    CHECK(c.m.why() == MP::kTurnedToZero);
    c.playing = false;
    CHECK(c.tick(203000) == MP::kNone);
    c.m.onStep(kStepUp, 208722);
    CHECK(c.level(208744, 1) == MP::kPlay);
}

static void turnedToZeroAndBack() {
    Car c;
    c.TABLE(500, kAa);
    c.level(900, 1);
    c.m.onStep(kStepDown, 1000);
    c.level(1020, 0);
    c.m.onStep(kStepUp, 1150);
    CHECK(c.level(1170, 2) == MP::kNone);
    CHECK(c.tick(2000) == MP::kNone);
}

static void zeroByTheCar() {
    {   // car 2026-12-15: an incoming call; the idle 401 repeats around it are not steps
        Car c;
        c.TABLE(400000, kAa);
        c.level(405000, 38);
        const uint8_t idle[] = {0,0,0,1};
        c.m.onStep(volumeStep(0x401, idle, 4), 437800);
        CHECK(c.level(437871, 0) == MP::kNone);
        CHECK(c.TABLE(437885, kCall1) == MP::kNone);
        CHECK(c.TABLE(437912, kCall2) == MP::kNone);
        CHECK(c.level(437980, 59, 0x19) == MP::kNone);
        CHECK(c.tick(438200) == MP::kNone);
        CHECK(!c.m.pausedByUs());
    }
    {   // car: shutdown puts our connection to state 01 with 0x012, not 0x008
        Car c;
        c.TABLE(1000, kAa);
        c.level(1100, 38);
        CHECK(c.TABLE(814925, kShut1) == MP::kNone);
        CHECK(c.level(814996, 0) == MP::kNone);
        CHECK(c.TABLE(815011, kShut2) == MP::kNone);
        CHECK(c.tick(815300) == MP::kNone);
    }
    {   // an old step down
        Car c;
        c.level(900, 5);
        c.m.onStep(kStepDown, 1000);
        c.level(1000 + MP::kStepMs + 1, 0);
        CHECK(c.tick(5000) == MP::kNone);
    }
}

static void nothingPlaying() {
    {   // muted in a voice session, the music comes back while still muted
        Car c;
        c.TABLE(500, kAa);
        c.playing = false;
        CHECK(c.TABLE(1000, kMute2) == MP::kNone);
        CHECK(c.tick(4000) == MP::kNone);
        c.playing = true;
        CHECK(c.tick(6000) == MP::kPause);
    }
    {   // muted while paused, play pressed much later: the driver's choice
        Car c;
        c.TABLE(500, kAa);
        c.playing = false;
        c.TABLE(1000, kMute2);
        c.tick(1000 + MP::kArmMs + 1);
        c.playing = true;
        CHECK(c.tick(60000) == MP::kNone);
        c.playing = false;
        CHECK(c.TABLE(70000, kAa) == MP::kNone);
    }
}

static void phoneStateLags() {
    {   // unmuted before the phone reported the pause: still plays, once the pause has arrived
        Car c;
        c.TABLE(500, kAa);
        c.level(600, 37);
        CHECK(c.TABLE(1000, kMute2) == MP::kPause);
        CHECK(c.TABLE(1300, kAa) == MP::kNone);
        c.playing = false;
        CHECK(c.tick(1500) == MP::kPlay);
    }
    {   // the driver pressed play while muted
        Car c;
        mute(c);
        c.playing = true;
        CHECK(c.tick(180000) == MP::kNone);
        CHECK(c.m.why() == MP::kPlayedMeanwhile);
        c.playing = false;
        CHECK(c.TABLE(185805, kAa) == MP::kNone);
    }
}

static void sessions() {
    Car c;
    mute(c);
    c.src.reset();
    c.m.reset();                         // the session ended: no play into the next one
    CHECK(c.TABLE(185805, kAa) == MP::kNone);
    CHECK(c.level(185900, 37) == MP::kNone);
    c.eligible = false;
    c.playing = true;
    CHECK(c.TABLE(190000, kMute1) == MP::kNone);
}

static void noTableYet() {   // no C03 seen: the volume turned to 0 still works
    Car c;
    c.level(900, 1);
    c.m.onStep(kStepDown, 1000);
    c.level(1050, 0);
    CHECK(c.tick(1400) == MP::kPause);
    c.playing = false;
    CHECK(c.level(9000, 2) == MP::kPlay);
}

int main() {
    decode();
    muteAndUnmute();
    unmuteByTurningUp();
    noResume();
    otherSourceWhileMuted();
    droppedDuringPrompt();
    muteOnOtherSource();
    routeReleasedWhileMuted();
    callWhileMuted();
    turnedToZero();
    turnedToZeroAndBack();
    zeroByTheCar();
    nothingPlaying();
    phoneStateLags();
    sessions();
    noTableYet();
    if (fails) { printf("test_mute_pause: %d failure(s)\n", fails); return 1; }
    printf("test_mute_pause OK\n");
    return 0;
}
