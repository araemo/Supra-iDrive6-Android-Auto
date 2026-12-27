// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
#ifndef CAR_VOLUME_INPUT_HPP
#define CAR_VOLUME_INPUT_HPP

#include "car/mute_pause.hpp"
#include "car/volume_level.hpp"
#include "most/client.hpp"

namespace nbt {
namespace car {

// The level as the car applied it. On the DSI callback thread: see the handler rules in most/client.hpp.
typedef void (*VolumeCb)(const CarVolume& v, void* user);
// The driver stepped the volume, on the knob or the steering wheel (car/mute_pause.hpp volumeStep). Same thread.
typedef void (*VolumeStepCb)(VolumeStep s, void* user);

// The car's master volume for the daemon's volume overlay. A consumer of the observe-only MOST client: it receives
// copies of AudioMaster's level status (car/volume_level.hpp) and adds no keys and no requests. The HMI keeps receiving
// the same messages and still draws its own volume bar.
class VolumeInput {
public:
    VolumeInput();

    // Before the client's start(). False: the client has no room for the route, and the volume stays silent.
    bool attach(most::Client& client, VolumeCb cb, void* user);
    // Also before start(): the steps. Independent of attach().
    bool attachSteps(most::Client& client, VolumeStepCb cb, void* user);

private:
    static void statusTramp(const most::View& m, void* self);
    static void stepTramp(const most::View& m, void* self);
    static void linkTramp(most::LinkState s, void* self);
    void onStatus(const most::View& m);
    void onLink(most::LinkState s);

    VolumeLevel level_;
    VolumeCb cb_;
    void* user_;
    VolumeStepCb step_cb_;
    void* step_user_;
};

} // namespace car
} // namespace nbt

#endif
