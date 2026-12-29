#pragma once

// What the player's hands move is heard (creak.h), beside the game's own sound: a stream of ours, silent until something moves.

#include "viewer/creak.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

namespace iso {

class HandSounds {
public:
    static const Creak::Kind kLever, kDoor, kPump; // hand_clips.cpp
    Creak lever{kLever}, door{kDoor}, pump{kPump};
    std::atomic<bool> on{true};
    std::atomic<float> loud{1}; // all of it
    static constexpr int kRate = 48000;

    HandSounds() = default;
    HandSounds(const HandSounds&) = delete;
    HandSounds& operator=(const HandSounds&) = delete;
    ~HandSounds() { if (stream_) SDL_DestroyAudioStream(stream_); }

    // Once; what cannot be opened is said once and is silent.
    void open() {
        if (std::exchange(tried_, true)) return;
        const SDL_AudioSpec as{SDL_AUDIO_F32, 2, kRate};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO)) stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &as, more, this);
        if (stream_ && SDL_ResumeAudioStreamDevice(stream_)) std::printf("hands: their sounds go to %s\n", SDL_GetCurrentAudioDriver());
        else std::printf("hands: no sounds: %s\n", SDL_GetError());
    }
    void make(float* to, int frames) {
        std::fill_n(to, size_t(frames) * 2, 0.0f);
        if (on.load(std::memory_order_relaxed)) for (Creak* c : {&lever, &door, &pump}) c->add(to, frames, float(kRate));
        for (float *at = to, by = loud.load(std::memory_order_relaxed); at < to + size_t(frames) * 2; at++) *at *= by;
    }

private:
    static void SDLCALL more(void* self, SDL_AudioStream* stream, int needs, int) {
        HandSounds& s = *static_cast<HandSounds*>(self);
        float some[512];
        for (int left = needs / int(sizeof(float) * 2); left > 0; left -= 256) s.make(some, std::min(left, 256)), SDL_PutAudioStreamData(stream, some, std::min(left, 256) * int(sizeof(float) * 2));
    }
    SDL_AudioStream* stream_ = nullptr;
    bool tried_ = false;
};

} // namespace iso
