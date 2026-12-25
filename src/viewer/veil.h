#pragma once

// How much of the world is let through: the game's own fades to and from black (LiveFrame::shade), which it draws over its picture and we over ours;
// and after a load nothing until she stands where she will, at her own height. docs/VR_MOMENTS.md, "Out of the dark".

#include <algorithm>
#include <cmath>

namespace iso {

class Veil {
public:
    static constexpr float kStill = 0.25f, kMost = 2, kOpens = 0.7f, kSoft = 0.25f; // seconds: at rest until it opens; waited for that at most; that takes; the game's fade taken up again after one of ours

    // Another level, or a save loaded.
    void begin() { *this = Veil{}; }
    // One of our own ways out of the dark has it from here: it is open.
    void open() { settled_ = true, opens_ = 1; }

    // A frame of the game's. `own`: seen with her own eyes; `height`: of those over her feet.
    void scene(float shade, bool own, const float body[3], float height) {
        shade_ = std::clamp(shade, 0.0f, 1.0f);
        const bool rests = std::hypot(body[0] - at_[0], body[1] - at_[1], body[2] - at_[2]) < 0.02f && height > 0.5f && height < 2.2f; // (a save's first frames have her in the air, and her eyes under the floor)
        std::copy_n(body, 3, at_);
        if (own && !rests) still_ = 0;
    }
    // Once a frame. `ours`: a scene is told our way now, and the game's fades in it are not seen.
    void frame(float dt, bool ours) {
        soft_ = ours ? 1 : std::max(soft_ - dt / kSoft, 0.0f);
        if (settled_) opens_ = std::min(opens_ + dt / kOpens, 1.0f);
        else if (shade_ < 1) still_ += dt, waited_ += dt, settled_ = still_ >= kStill || waited_ >= kMost;
    }
    bool settling() const { return !settled_; }
    float shade() const { return shade_; } // the game's
    float light() const { return smooth(1 - shade_ * (1 - soft_)) * smooth(opens_); }

private:
    static float smooth(float x) { return x * x * (3 - 2 * x); }
    float shade_ = 0, still_ = 0, waited_ = 0, opens_ = 0, soft_ = 0, at_[3] = {1e9f, 0, 0};
    bool settled_ = false;
};

} // namespace iso
