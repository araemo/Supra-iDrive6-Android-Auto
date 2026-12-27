// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef CAR_MUTE_PAUSE_HPP
#define CAR_MUTE_PAUSE_HPP

// Mute -> pause (NBT_MUTE_PAUSE; native audio only). In Bluetooth audio mode the car pauses the phone over AVRCP when
// the driver mutes; in native audio nothing told the phone, so the music ran on silently.
//
//   muted             ConnectionMaster table (MOST 03/00 C03) lists connection 0x008 (eSRC_MUTE) as up. The car adds it
//                     ~30 ms after the mute press and takes it out on the unmute (every mute in the F30 logs 2026-12-09
//                     to 12-20). Our own connection's state 01 is not the signal: it also shows with 0x012 at shutdown.
//   turned down to 0  No 0x008 then: the entertainment level (MOST 20/00 C08, TYPE 00) reaches 0 right after a step
//                     down on the knob (15/xx C01) or the steering wheel (15/xx 401). A 0 without a step down is the
//                     car's own (an incoming call, a source change, shutdown) and is ignored.
//
// Pauses only while Android Auto is the car's audio source (car/source_tracker.hpp). Plays again only what it paused,
// once the car is neither muted nor at 0 and our connection is audible; another source taking over ends that.
//
// Pure: the caller feeds events (under its lock) and calls tick() from the main loop. Host-tested in
// tests/test_mute_pause.cpp with the car's own sequences.

#include "car/source_tracker.hpp"

#include <stddef.h>
#include <stdint.h>

namespace nbt {
namespace car {

static const uint16_t kMuteConn = 0x008;   // eSRC_MUTE

enum VolumeStep { kStepNone, kStepDown, kStepUp };

// A volume step from a Status of FBlock 0x15. fkt 401 (steering wheel) and the 4-byte C01 (centre console): byte 2 is
// 01 down / 02 up / 00 idle, repeated all the time. The F30's C01 has two bytes: 01 down / 02 up / 00 stopped, notches.
inline VolumeStep volumeStep(int fkt, const uint8_t* d, size_t n) {
    uint8_t b = 0;
    if ((fkt == 0x401 || fkt == 0xC01) && n >= 3) b = d[2];
    else if (fkt == 0xC01 && n == 2) b = d[0];
    return b == 1 ? kStepDown : b == 2 ? kStepUp : kStepNone;
}

class MutePause {
public:
    enum Action { kNone, kPause, kPlay };
    enum Why { kNoReason, kMuted, kTurnedToZero, kUnmuted, kSourceLost, kPlayedMeanwhile, kNoResume };
    // eligible: native audio with a session; ours: Android Auto is the car's audio source, or the car has not said yet;
    // playing: the phone reports media playing.
    struct Now {
        uint32_t ms;
        bool eligible, ours, playing;
        Now(uint32_t t, bool e, bool o, bool p) : ms(t), eligible(e), ours(o), playing(p) {}
    };
    static const uint32_t kStepMs = 400;       // step down -> level 0: 20-120 ms on the car
    static const uint32_t kArmMs = 15000;      // muted while nothing plays (a voice session): music back this soon is paused
    static const uint32_t kPhoneMs = 1500;     // the phone still reports playing this long after our PAUSE
    static const uint32_t kReleasedMs = 1000;  // our route is released: play this long after the volume is back

    static const uint32_t kLostMs = 2000;      // not ours for this long = a real switch; the car once dropped our
                                               // connection for 0.9 s during a prompt (2026-12-09)

    explicit MutePause(uint32_t hold_ms = 250, bool resume = true)
        : hold_ms_(hold_ms), resume_(resume), muted_(false), have_table_(false), conn_up_(false), conn_listed_(false),
          level_(-1) { reset(); }

    // Session start / end: nothing pending, nothing paused by us. What the car last said (mute, level) stays true.
    void reset() {
        armed_ = zero_ = paused_ = back_ = step_ = lost_ = false;
        armed_ms_ = zero_ms_ = paused_ms_ = back_ms_ = step_ms_ = lost_ms_ = 0;
        why_ = kNoReason;
    }

    void onStep(VolumeStep s, uint32_t now) {
        if (s == kStepDown) { step_ = true; step_ms_ = now; }
        else if (s == kStepUp) step_ = false;
    }

    // One C03 table; media_conn: our audio connection.
    Action onTable(const uint8_t* p, size_t n, uint16_t media_conn, const Now& now) {
        if (!p || n < 2 || (n - 2) % 3 != 0) return kNone;
        have_table_ = true;
        conn_up_ = tableHasConn(p, n, media_conn);
        conn_listed_ = tableHasConnAnyState(p, n, media_conn);
        const bool muted = tableHasConn(p, n, kMuteConn);
        if (muted && !muted_) { armed_ = true; armed_ms_ = now.ms; zero_ = false; }
        if (!muted) armed_ = false;
        muted_ = muted;
        return tick(now);
    }

    // One C08 level; type 0 = entertainment, anything else (nav, phone, voice) is not the music's volume.
    Action onLevel(int level, int type, const Now& now) {
        if (type != 0) return kNone;
        if (level > 0) zero_ = false;
        else if (level_ != 0 && !muted_ && step_ && now.ms - step_ms_ <= kStepMs) { zero_ = true; zero_ms_ = now.ms; }
        level_ = level;
        return tick(now);
    }

    // Main loop, and after every event.
    Action tick(const Now& now) {
        why_ = kNoReason;
        if (!now.eligible) return kNone;
        if (!now.ours) {
            armed_ = zero_ = back_ = false;
            if (!paused_) return kNone;
            if (!lost_) { lost_ = true; lost_ms_ = now.ms; }
            else if (now.ms - lost_ms_ >= kLostMs) { paused_ = false; why_ = kSourceLost; }
            return kNone;
        }
        lost_ = false;
        if (armed_ && now.ms - armed_ms_ > kArmMs) armed_ = false;
        if (armed_ && now.playing) return pause(kMuted, now.ms);
        if (zero_ && now.ms - zero_ms_ >= hold_ms_) {
            zero_ = false;
            if (now.playing) return pause(kTurnedToZero, now.ms);
        }
        if (!paused_) return kNone;
        if (now.playing) {   // our PAUSE is still on its way, or the driver pressed play
            if (now.ms - paused_ms_ >= kPhoneMs) { paused_ = back_ = false; why_ = kPlayedMeanwhile; }
            return kNone;
        }
        if (muted_ || level_ == 0) { back_ = false; return kNone; }
        if (!back_) { back_ = true; back_ms_ = now.ms; }
        // Listed but not up: not audible yet (~0.3 s after an unmute), or the car suspended it (a call). Not listed:
        // our idle release dropped the route, so no table will say it is up.
        if (have_table_ && !conn_up_ && (conn_listed_ || now.ms - back_ms_ < kReleasedMs)) return kNone;
        paused_ = back_ = false;
        why_ = resume_ ? kUnmuted : kNoResume;
        return resume_ ? kPlay : kNone;
    }

    bool pausedByUs() const { return paused_; }
    bool muted() const { return muted_; }
    Why why() const { return why_; }   // of the last call; kNoReason: nothing worth a log line

private:
    Action pause(Why why, uint32_t ms) {
        armed_ = zero_ = back_ = false;
        paused_ = true;
        paused_ms_ = ms;
        why_ = why;
        return kPause;
    }

    uint32_t hold_ms_;
    bool resume_;
    bool muted_;                                   // 0x008 is up
    bool have_table_, conn_up_, conn_listed_;      // our connection in the last table
    int level_;                                    // last entertainment level, -1: none yet
    bool armed_, zero_, paused_, back_, step_, lost_;   // mute to act on / 0 held / paused by us / volume is back / step down / source gone
    uint32_t armed_ms_, zero_ms_, paused_ms_, back_ms_, step_ms_, lost_ms_;
    Why why_;
};

} // namespace car
} // namespace nbt

#endif
