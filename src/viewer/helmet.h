#pragma once

// What she wears over her head and looks out of (a spacesuit's helmet). The game has it fixed to its camera; here the head is inside it: a little
// free, and past that it is taken along, a moment behind. docs/VR_MOMENTS.md, "The helmet".

#include "render/math3d.h"

#include <algorithm>
#include <cmath>

namespace iso {

class Helmet {
public:
    static constexpr float kFree = 0.035f, kRoom = 0.006f;       // how far the head goes in it before it is taken along: radians (2 degrees), metres
    static constexpr float kLag = 0.055f;                         // seconds behind, past that:
    static constexpr float kMostTurn = 0.105f, kMostWay = 0.014f; // and no more than so far off in all (6 degrees)
    static constexpr gt3r::render::Vec3 kNeck{0, -0.11f, 0.07f}; // what they both turn about, from between the eyes (up is y, behind is z)

    // The head in its room, between the eyes: a turn and a place. A turn of it by the stick is of the room, and is not felt in here.
    struct Pose { gt3r::render::Vec3 at; float x = 0, y = 0, z = 0, w = 1; };

    void clear() { on_ = false; }
    // Once a frame.
    void frame(float dt, const Pose& head) {
        const gt3r::render::Vec3 neck = head.at + turned(head, kNeck);
        if (!on_ || !(dt < 0.25f) || gt3r::render::length(neck - neck_) > 0.5f) { is_ = head, neck_ = neck, on_ = true; return; }
        const float share = 1 - std::exp(-dt / kLag);
        // From the helmet to the head, as a turn about one axis.
        Pose off = times(turned_back(is_), head);
        if (off.w < 0) off.x = -off.x, off.y = -off.y, off.z = -off.z, off.w = -off.w;
        const float sine = std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z), angle = 2 * std::atan2(sine, off.w);
        if (angle > kFree) {
            const float left = std::min(kFree + (angle - kFree) * (1 - share), kMostTurn), by = (angle - left) / 2, s = std::sin(by) / sine;
            const gt3r::render::Vec3 at = is_.at;
            is_ = times(is_, {{}, off.x * s, off.y * s, off.z * s, std::cos(by)}), is_.at = at;
            const float n = 1 / std::sqrt(is_.x * is_.x + is_.y * is_.y + is_.z * is_.z + is_.w * is_.w);
            is_.x *= n, is_.y *= n, is_.z *= n, is_.w *= n;
        }
        const gt3r::render::Vec3 way = neck - neck_;
        if (const float far = gt3r::render::length(way); far > kRoom) neck_ = neck_ + way * ((far - std::min(kRoom + (far - kRoom) * (1 - share), kMostWay)) / far);
        is_.at = neck_ - turned(is_, kNeck);
    }
    // Where the head would be if it sat in it as the game has it: what is fixed to the game's camera is fixed to this.
    const Pose& pose() const { return is_; }

    static gt3r::render::Vec3 turned(const Pose& q, const gt3r::render::Vec3& v) {
        const gt3r::render::Vec3 u{q.x, q.y, q.z}, t = gt3r::render::cross(u, v) * 2.0f;
        return v + t * q.w + gt3r::render::cross(u, t);
    }

private:
    static Pose turned_back(const Pose& q) { return {{}, -q.x, -q.y, -q.z, q.w}; }
    static Pose times(const Pose& a, const Pose& b) {
        return {{}, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    }
    bool on_ = false;
    Pose is_;
    gt3r::render::Vec3 neck_{};
};

} // namespace iso
