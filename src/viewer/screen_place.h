#pragma once

// Where the game's interface hangs in the room: ahead of the head, level, and staying put while the player looks about it. Only when
// they have turned well away does it come round again, all the way, so that it neither sticks to the face nor is lost.

#include <cmath>

namespace iso {

class ScreenPlace {
public:
    static constexpr float kFar = 40 * 0.0174533f, kNear = 1.5f * 0.0174533f; // radians off where it sets out, and where it has arrived

    // `yaw`: the head's, to the left (radians); `restart`: it is put straight ahead at once.
    void frame(float yaw, float x, float y, float z, float dt, bool restart) {
        if (restart || !placed_) yaw_ = yaw, x_ = x, y_ = y, z_ = z, placed_ = true, coming_ = false;
        const float off = std::remainder(yaw - yaw_, 6.2831853f), away = std::hypot(x - x_, y - y_, z - z_);
        if (std::abs(off) > kFar || away > 0.5f) coming_ = true;
        else if (std::abs(off) < kNear && away < 0.03f) coming_ = false;
        if (!coming_) return;
        const float share = 1 - std::exp(-dt / 0.18f);
        yaw_ += off * share, x_ += (x - x_) * share, y_ += (y - y_) * share, z_ += (z - z_) * share;
    }
    float yaw() const { return yaw_; }
    // A point `ahead` of where the head was: its middle.
    float x(float ahead) const { return x_ - std::sin(yaw_) * ahead; }
    float y() const { return y_; }
    float z(float ahead) const { return z_ - std::cos(yaw_) * ahead; }

private:
    float yaw_ = 0, x_ = 0, y_ = 0, z_ = 0;
    bool placed_ = false, coming_ = false;
};

} // namespace iso
