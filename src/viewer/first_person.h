#pragma once

// Where the player's eyes are in the game's world, and which way the room faces in it. The game says where he stands; from
// there up it is ours: no bob, no sway, no roll, and the head's own turns are the only ones the horizon knows. Angles are
// radians to the right, the game's way; a headset's room runs the other way and has its z behind.

#include <algorithm>
#include <cmath>

namespace iso {

struct Comfort {
    bool snap = true;        // turns by steps; else smoothly, as fast as the stick is pushed, at once
    float step = 45;         // degrees
    float turn_speed = 120;  // degrees a second, pushed all the way
    bool body = false;       // the player's own body shown
    bool operator==(const Comfort&) const = default;
};

class FirstPerson {
public:
    static constexpr float kScenes = 36; // the game's frames a second
    static constexpr float kStanding = 1.57f, kCrouched = 0.95f, kDead = 0.15f; // metres over the feet, as the game's camera; of a stick

    // The headset's head in its room: where it is, and its yaw to the left (as OpenXR has it).
    struct Head { float x = 0, y = 0, z = 0, left = 0; };

    // Starts looking the way the room's front shall face.
    void begin(float facing, const Head& head) {
        facing_ = facing, from_[0] = head.x, from_[1] = head.y, from_[2] = head.z;
        height_ = 0, wish_[0] = wish_[1] = 0, seen_ = false, on_ = true;
    }
    void end() { on_ = false; }
    bool on() const { return on_; }

    // What the game's frame says: where he stands and how high its camera is over that.
    void scene(const float body[3], float camera_height) {
        const float d[3] = {body[0] - last_[0], body[1] - last_[1], body[2] - last_[2]};
        const bool near = seen_ && std::hypot(d[0], d[1], d[2]) < 0.75f;
        const float went = std::hypot(d[0], d[2]);
        for (int k = 0; k < 2; k++) real_[k] = near ? real_[k] + (d[k * 2] * kScenes - real_[k]) * 0.5f : 0;
        // Does he get on as he is told to? (One frame of the game's may be short; against a wall they all are.)
        const float told = std::hypot(wish_[0], wish_[1]) / kScenes, along = told > 0 && near ? (d[0] * wish_[0] + d[2] * wish_[1]) / (told * kScenes) : 0;
        slow_ = along > 0.5f * told && along > 0.8f * went ? 0 : slow_ + 1;
        if (!near) for (int k = 0; k < 3; k++) at_[k] = body[k]; // (put somewhere else: at once)
        for (int k = 0; k < 3; k++) last_[k] = body[k];
        crouched_ = crouched_ ? camera_height < 1.3f : camera_height < 1.15f;
        seen_ = true, since_ = 0;
    }

    // How he means to walk, m/s over the world's x and z.
    void wish(float x, float z) { wish_[0] = x, wish_[1] = z; }

    // Once a frame. `turn`: the stick, -1..1 to the right. True: a step was turned (what was drawn before is no help now).
    bool frame(float turn, const Comfort& comfort, const Head& head, float dt) {
        const float pushed = std::abs(turn);
        bool stepped = false;
        float by = 0;
        if (comfort.snap) {
            if (pushed > 0.6f && !held_) by = std::copysign(comfort.step, turn), held_ = stepped = true;
            if (pushed < 0.3f) held_ = false;
        } else {
            held_ = pushed >= 0.3f; // (a change of setting with the stick held turns no step)
            if (pushed > kDead) by = std::copysign(std::min((pushed - kDead) / (1 - kDead), 1.0f) * comfort.turn_speed * dt, turn);
        }
        if (by != 0) { // about the head, not about the room's middle: the eyes stay where they are
            const float before[2] = {across(head.x - from_[0], head.z - from_[2]), along(head.x - from_[0], head.z - from_[2])};
            facing_ = std::remainder(facing_ + by * 0.0174533f, 6.2831853f);
            const float s = std::sin(facing_), c = std::cos(facing_); // (the room's own x and z that give the same again)
            from_[0] = head.x - (c * before[0] - s * before[1]), from_[2] = head.z + (s * before[0] + c * before[1]);
        }
        // The game's frames come unevenly and its steps with them: while he gets on, the eyes go just as fast as he means to,
        // and are led to where he is by so little that it does not show. Standing, soon.
        since_ += dt;
        const bool walks = wish_[0] != 0 || wish_[1] != 0, gets_on = walks && slow_ < 2;
        const float speed[3] = {gets_on ? wish_[0] : walks ? real_[0] : 0, 0, gets_on ? wish_[1] : walks ? real_[1] : 0};
        const float share = 1 - std::exp(-dt / (gets_on ? 0.35f : 0.09f)), rise = 1 - std::exp(-dt / 0.09f);
        for (int k = 0; k < 3; k++) {
            at_[k] += speed[k] * dt;
            at_[k] += (last_[k] + speed[k] * std::min(since_, 0.06f) - at_[k]) * (k == 1 ? rise : share);
        }
        const float height = crouched_ ? kCrouched : kStanding;
        height_ = height_ <= 0 ? height : height_ + (height - height_) * (1 - std::exp(-dt / 0.09f));
        return stepped;
    }

    float facing() const { return facing_; }
    // The way the head looks, for the game.
    float heading(const Head& head) const { return std::remainder(facing_ - head.left, 6.2831853f); }
    // The room's own origin in the game's world: a point (x, y, z) of the room is there + across, y and along.
    void origin(float out[3]) const {
        out[0] = at_[0] - across(from_[0], from_[2]), out[1] = at_[1] + height_ - from_[1], out[2] = at_[2] - along(from_[0], from_[2]);
    }
    float across(float x, float z) const { return std::cos(facing_) * x - std::sin(facing_) * z; }  // the world's x
    float along(float x, float z) const { return -std::sin(facing_) * x - std::cos(facing_) * z; }  // the world's z

private:
    float facing_ = 0, height_ = 0, since_ = 0;
    float from_[3] = {}, at_[3] = {}, last_[3] = {}, real_[2] = {}, wish_[2] = {};
    int slow_ = 9; // the game's frames in which he did not get on
    bool on_ = false, seen_ = false, held_ = false, crouched_ = false;
};

// A stick as a direction to walk in: nothing near its middle, then evenly up to 1.
inline void walk_from(float x, float ahead, float out[2]) {
    const float pushed = std::hypot(x, ahead), share = pushed > FirstPerson::kDead ? std::min((pushed - FirstPerson::kDead) / (0.95f - FirstPerson::kDead), 1.0f) / pushed : 0;
    out[0] = x * share, out[1] = ahead * share;
}

} // namespace iso
