#pragma once

// Where the player's eyes are in the game's world, and which way the room faces in it. The game says where she stands; from
// there up it is ours: no bob, no sway, no roll, and the head's own turns are the only ones the horizon knows. Angles are
// radians to the right, the game's way; a headset's room runs the other way and has its z behind.

#include <algorithm>
#include <cmath>
#include <utility>

namespace iso {

struct Comfort {
    bool snap = true;        // turns by steps; else smoothly, as fast as the stick is pushed, at once
    float step = 45;         // degrees
    float turn_speed = 120;  // degrees a second, pushed all the way
    int walk_by = 0;         // ahead is where this points: the head, the off hand (the left), the primary one
    float straight = 15;     // degrees: a stick pushed this near to straight ahead, back or aside goes just there (a bow-tie dead zone)
    bool body = false;       // the player's own body shown
    bool hands = true;       // her hands, where the controllers are
    bool flat = false;       // the scenes that move her head by themselves on a flat screen before the player, as they were made to be seen
    bool blink = true;       // the scenes that move her head by themselves told with a blink (viewer/moments.h), else as the game plays them
    bool cards = true;       // cards put in by hand
    bool things = true;      // loose things taken in the hand, and thrown
    bool wheel = true;       // what she carries is chosen at the hand (viewer/wheel.h); off: on the game's own screen
    bool creaks = true;      // levers and doors are heard as a hand moves them (creak.h)
    float creak_loud = 0.4f; // and how loud, of the recordings as they are
    bool wheel_ray = true;   // the ray from the hand to it is seen
    bool wheel_to_hand = true; // it faces the hand; else the eyes
    bool ladder_shift = false; // off a ladder's top: the eyes go there, quick and straight; off: a blink
    bool ladder_solid = true; // an open hand stops at a ladder's rungs and rails (viewer/rung_grip.h)
    bool ladders = true;     // ladders climbed hand over hand (viewer/ladder.h); off: by the button, as the game has it
    bool vents = false;      // vents gone into and through by hand (viewer/crawl.h), tried and left; off: she walks, up a slope and down it
    bool vent_stick = false; // and by the stick as well
    float crawling = 0.62f;  // metres, her eyes over a vent's floor, by hand: so that an arm reaches it
    bool knows_vents = false; // the floor's silhouettes were done as shown
    bool calls = true;       // what goes into her pockets pulses slowly where it lies (glow.h, Call)
    bool knows_flares = false; // she has lit a flare: the player needs no telling how
    bool knows_stash = false;  // and has put something away at her chest
    bool own_flares = true;  // flares are things of ours (viewer/flares.h); off: the game's own, seen where the hands have them
    bool flares = true;      // the flare she holds is in the player's hand, lit and thrown by it; off: the game's own way
    float standing = 1.49f, crouched = 0.87f; // metres, her eyes over her feet. (The game's camera: 1.57 and 0.95; by that the top of low openings went through the head.)
    float hand_size = 1.2f;  // times the game's own mesh of them: its cups and cans are 1.3 times life size, her hands are not
    float hand_lean = 25;    // degrees that her hands are tipped back about the controllers' grips, as a hand round a handle is
    bool operator==(const Comfort&) const = default;
};

class FirstPerson {
public:
    static constexpr float kLean = 0.15f; // metres the head goes from over her feet before they follow
    static constexpr float kBefore = 1.5f, kLevel = 0.8f, kNearest = 0.38f, kLowest = 0.8f; // metres: before a screen from here on; as high as it from here on; no nearer to it by the stick; no lower for it
    static constexpr float kStanding = Comfort{}.standing, kCrouched = Comfort{}.crouched, kDead = 0.15f; // until frame() says otherwise; of a stick

    // The headset's head in its room: where it is, and its yaw to the left (as OpenXR has it).
    struct Head { float x = 0, y = 0, z = 0, left = 0; };

    // Starts looking the way the room's front shall face.
    void begin(float facing, const Head& head) {
        facing_ = facing, from_[0] = head.x, from_[1] = head.y, from_[2] = head.z, was_ = head;
        height_ = 0, wish_[0] = wish_[1] = 0, seen_ = false, on_ = true;
        for (int k = 0; k < 2; k++) wall_[k] = pull_[k] = 0;
        before_ = levels_ = is_led_ = false;
    }
    // Something takes the eyes along (viewer/fall.h): they are at `to`, and what the head does in its room from the first of it on is over that; once a frame, before frame().
    void led(const float to[3], const Head& head) {
        if (const float over[2] = {}; !std::exchange(is_led_, true)) head_is_off(head, over);
        std::copy_n(to, 3, led_to_), height_ = stands_, sinks_ = 0;
        for (int k = 0; k < 3; k++) at_[k] = to[k] - (k == 1 ? height_ : 0);
        for (int k = 0; k < 2; k++) last_[k * 2] = at_[k * 2], went_[k] = moved_[k], pull_[k] = wall_[k] = 0; // (what was left of her walk is not to draw them aside)
    }
    // Where the eyes would be as she stands there, whatever the head did up or down.
    void middle(const Head& head, float out[3]) const { eyes(head, out), out[1] = at_[1] + height_; }
    // They are her own again, where they are; she gets up under them, as out of a crouch. After scene().
    void gets_up() {
        if (!std::exchange(is_led_, false)) return;
        for (int k = 0; k < 2; k++) at_[k * 2] = led_to_[k * 2];
        stay(), at_[1] = last_[1], height_ = std::clamp(led_to_[1] - last_[1], 0.3f, stands_), sinks_ = 0;
        quick_ = kQuick * std::min((stands_ - crouches_) / std::max(stands_ - height_, 0.01f), 1.0f); // (from lower, and no faster)
    }
    bool is_led() const { return is_led_; }
    // How far the head has gone aside in its room since they are led; and that made nothing: they stay where they are, and her feet are meant to be under them. Before gets_up().
    void aside(const Head& head, float out[2]) const { out[0] = is_led_ ? across(head.x - from_[0], head.z - from_[2]) : 0, out[1] = is_led_ ? along(head.x - from_[0], head.z - from_[2]) : 0; }
    void under(const Head& head) {
        float off[2];
        aside(head, off), led_to_[0] += off[0], led_to_[2] += off[1];
        if (const float none[2] = {}; is_led_) head_is_off(head, none);
    }
    // The eyes are so far off where they would be: a wall keeps the head, or a hand presses it up. Until said otherwise; she knows nothing of it.
    void keeps(const float by[3]) { std::copy_n(by, 3, kept_); }
    void end() { on_ = false; }
    bool on() const { return on_; }

    // What the game's frame says: where she stands, how high its camera is over that, and how far of `went` she had been moved.
    void scene(const float body[3], float camera_height, const double moved[2]) {
        const float d[3] = {body[0] - last_[0], body[1] - last_[1], body[2] - last_[2]};
        const bool near = seen_ && std::hypot(d[0], d[1], d[2]) < 0.75f;
        const float told[2] = {float(moved[0] - moved_[0]), float(moved[1] - moved_[1])}, far = std::hypot(told[0], told[1]);
        // Moved by something else (a lift, a push)? What she was told, or what a wall leaves of it, lies in the ball over that way.
        if (near && std::hypot(d[0] - told[0] / 2, d[2] - told[1] / 2) > far / 2 + (far < 0.001f ? 0.0005f : 0.004f)) carried_ = 0;
        // Did she go as she was told? If not it is a wall, and she slides along it or stands. Believed over a few of the game's
        // frames: a door's frame brushed holds her for one, and is not to be felt.
        if (near && far > 0.001f) {
            const float miss[2] = {told[0] - d[0], told[1] - d[2]}, short_by = std::hypot(miss[0], miss[1]);
            const float into = short_by > 0 ? (told[0] * miss[0] + told[1] * miss[1]) / short_by : 0; // how far she was told to go into it
            const float holds = short_by < 0.004f + 0.1f * far || into <= 0 ? 0 : std::min(short_by / into, 1.0f);
            for (int k = 0; k < 2; k++) wall_[k] += ((holds > 0 ? miss[k] / short_by * holds : 0) - wall_[k]) * 0.5f;
        }
        if (!near) { // (put somewhere else: at once)
            for (int k = 0; k < 3; k++) at_[k] = body[k];
            for (int k = 0; k < 2; k++) wall_[k] = pull_[k] = 0;
        }
        for (int k = 0; k < 3; k++) last_[k] = body[k];
        for (int k = 0; k < 2; k++) moved_[k] = moved[k];
        if (camera_height > 0.5f) crouched_ = crouched_ ? camera_height < 1.3f : camera_height < 1.15f; // (a loaded save's first frame has it far under the floor)
        seen_ = true;
    }

    // Something of the game's has moved her while the eyes stayed: she comes to them, not they to her. After scene().
    void stay() {
        if (!seen_ || std::hypot(at_[0] - last_[0], at_[2] - last_[2]) > 0.9f) return;
        for (int k = 0; k < 2; k++) went_[k] = moved_[k] + double(at_[k * 2] - last_[k * 2]), wall_[k] = pull_[k] = 0;
    }

    // The terminal's screen ahead (its middle, and the way it faces over x and z), or none: once a frame, before frame(). Close to it the eyes
    // are as high as it, as in a crouch; and nothing the game has there stops them or pushes them back (before_screen).
    void screen(const float* at, const float* faces, const Head& head) {
        bool now = false, level = false;
        if (at) {
            float eye[3];
            eyes(head, eye);
            const float to[2] = {eye[0] - at[0], eye[2] - at[2]}, out = to[0] * faces[0] + to[1] * faces[1], aside = std::abs(to[0] * faces[1] - to[1] * faces[0]);
            now = out > 0 && out < (before_ ? kBefore + 0.25f : kBefore) && aside < (before_ ? 0.85f : 0.65f);
            level = now && out < (levels_ ? kLevel + 0.1f : kLevel) && aside < (levels_ ? 0.55f : 0.45f);
            for (int k = 0; k < 2; k++) faces_[k] = faces[k];
            before_by_ = out;
            // (as high as it from how the head is held now: the head's own ups and downs stay its own)
            if (level && !levels_) level_ = std::max(at[1] - at_[1] - (head.y - from_[1]), kLowest);
        }
        before_ = now, levels_ = level;
    }

    // How she means to walk, m/s over the world's x and z.
    void wish(float x, float z) { wish_[0] = x, wish_[1] = z; }
    // How far that has taken the eyes, all told: for the game, whose player is moved by the same.
    const double* went() const { return went_; }
    // Since last asked, in metres: how far the eyes were meant to go, and how far they went without that: in all, as nothing
    // was meant, and at most in a frame.
    struct Steadiness { float walked, led, idle, most; };
    Steadiness steadiness() { return {std::exchange(walked_, 0.0f), std::exchange(led_, 0.0f), std::exchange(idle_, 0.0f), std::exchange(most_, 0.0f)}; }

    // Once a frame. `turn`: the stick, -1..1 to the right. True: a step was turned (what was drawn before is no help now).
    // `carries`: she can be walked now, so that she comes along as one steps or leans in the room.
    bool frame(float turn, const Comfort& comfort, const Head& head, float dt, bool carries = true) {
        stands_ = comfort.standing, crouches_ = comfort.crouched;
        // The room itself set anew (the headset recentred, or put on again elsewhere): what is seen stays as it was.
        const float turned = std::remainder(head.left - was_.left, 6.2831853f);
        if (std::hypot(head.x - was_.x, head.z - was_.z) > 0.25f + 3 * std::min(dt, 0.1f) || std::abs(turned) > 1.0f) {
            const float off[2] = {across(was_.x - from_[0], was_.z - from_[2]), along(was_.x - from_[0], was_.z - from_[2])};
            facing_ = std::remainder(facing_ + turned, 6.2831853f);
            head_is_off(head, off);
        }
        was_ = head;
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
            head_is_off(head, before);
        }
        if (before_) { before_screen(head, dt, carries); return stepped; }
        // The eyes go at once, and as far as is meant. The game hears how far, and moves her by just that a frame or two
        // later: where she is and what she has yet to be moved by is where they are. Only where she did not go as she was told
        // is there anything to make up for, and that is drawn in as by a spring, which starts and ends gently.
        for (int k = 0; k < 2; k++) went_[k] += double(wish_[k] * dt);
        // And as one goes by one's own feet: a lean is one's own, further than that she is walked after the head, and wholly under it while
        // the stick walks her. The eyes never feel it: what stops her (a table leant over) does not stop a head. What she could not follow of it
        // stays a lean, and she comes after as soon as she can.
        float off[2] = {across(head.x - from_[0], head.z - from_[2]), along(head.x - from_[0], head.z - from_[2])};
        if (const float far = std::hypot(off[0], off[1]); carries && seen_ && far > 0.001f) {
            const float share = std::max(1 - kLean / far, wish_[0] != 0 || wish_[1] != 0 ? 1 - std::exp(-dt / 0.3f) : 0.0f);
            const float go = std::min(share, 3.5f * std::min(dt, 0.1f) / far);
            if (go > 0) {
                const float by[2] = {off[0] * go, off[1] * go}, stopped = into_wall(by);
                const float goes[2] = {by[0] - wall_[0] * stopped, by[1] - wall_[1] * stopped};
                // (into what stops her she is told to go only so far as to find whether it still does: else she would leap once it does not)
                const float tries = std::min(1.0f, stopped > 0 ? (0.006f + 0.15f * std::hypot(goes[0] + wish_[0] * dt, goes[1] + wish_[1] * dt)) / stopped : 1.0f);
                for (int k = 0; k < 2; k++) went_[k] += double(goes[k] + wall_[k] * stopped * tries), at_[k * 2] += goes[k], off[k] -= goes[k];
                head_is_off(head, off);
            }
        }
        const float ahead[2] = {float(went_[0] - moved_[0]), float(went_[1] - moved_[1])}, step = std::hypot(wish_[0], wish_[1]) * dt;
        constexpr float kSpring = 12; // a second: most of it made up for in a quarter of one
        const float walks = into_wall(wish_), leads = into_wall(ahead);
        float led[2];
        for (int k = 0; k < 2; k++) {
            at_[k * 2] += wish_[k] * dt - wall_[k] * walks * dt;
            const float off = at_[k * 2] - (last_[k * 2] + ahead[k] - wall_[k] * leads), push = (pull_[k] + kSpring * off) * dt, less = std::exp(-kSpring * dt);
            led[k] = (off + push) * less - off; // (the spring's exact course over the frame, however long)
            pull_[k] = (pull_[k] - kSpring * push) * less;
            at_[k * 2] += led[k];
        }
        // Without the stick, and nothing else moving her, she is where the head's own steps took her, or a wall let her: the eyes stay.
        since_stick_ = step > 0 ? 0 : since_stick_ + dt;
        carried_ += dt;
        if (carries && since_stick_ > 0.5f && carried_ > 1) {
            float off[2] = {across(head.x - from_[0], head.z - from_[2]), along(head.x - from_[0], head.z - from_[2])};
            for (int k = 0; k < 2; k++) off[k] -= led[k], led[k] = 0;
            head_is_off(head, off);
        }
        const float one = std::hypot(led[0], led[1]);
        led_ += one, walked_ += step, most_ = std::max(most_, one);
        if (step == 0) idle_ += one;
        rise(dt);
        return stepped;
    }

    float facing() const { return facing_; }
    // The way the head looks, for the game.
    float heading(const Head& head) const { return std::remainder(facing_ - head.left, 6.2831853f); }
    // The room's own origin in the game's world: a point (x, y, z) of the room is there + across, y and along.
    void origin(float out[3]) const {
        out[0] = at_[0] - across(from_[0], from_[2]) + kept_[0], out[1] = at_[1] + height_ - from_[1] + kept_[1], out[2] = at_[2] - along(from_[0], from_[2]) + kept_[2];
    }
    void eyes(const Head& head, float out[3]) const { origin(out), out[0] += across(head.x, head.z), out[1] += head.y, out[2] += along(head.x, head.z); }
    float across(float x, float z) const { return std::cos(facing_) * x - std::sin(facing_) * z; }  // the world's x
    float along(float x, float z) const { return -std::sin(facing_) * x - std::cos(facing_) * z; }  // the world's z

    // How far the head is from over her, over the world's x and z.
    float leans(const Head& head) const { return std::hypot(head.x - from_[0], head.z - from_[2]); }

private:
    static constexpr float kQuick = 14; // a second
    void rise(float dt) {
        if (is_led_) return;
        at_[1] += (last_[1] - at_[1]) * (1 - std::exp(-dt / 0.09f));
        const float stands = crouched_ ? crouches_ : stands_, height = levels_ ? std::min(stands, level_) : stands;
        if (height_ <= 0) height_ = height, sinks_ = 0;
        else { // (a crouch begins and ends softly: 0.55 m in 0.35 s, never faster than 3 m/s)
            const float off = height_ - height, turns = sinks_ + quick_ * off, fades = std::exp(-quick_ * dt);
            height_ = height + (off + turns * dt) * fades, sinks_ = (sinks_ - quick_ * turns * dt) * fades;
            if (std::abs(off) < 0.005f || crouched_) quick_ = kQuick;
        }
    }
    // Before a terminal's screen nothing that she stands against is felt: the eyes go where the head and the stick take them, though not
    // nearer to the screen by the stick than kNearest, and nothing draws them back. She comes after them as well as the desk and the chair
    // let her, and what she lacks is as a lean: away from the screen again she makes up for it, and they do not notice.
    void before_screen(const Head& head, float dt, bool carries) {
        float eye[2] = {at_[0] + across(head.x - from_[0], head.z - from_[2]), at_[2] + along(head.x - from_[0], head.z - from_[2])};
        float goes[2] = {wish_[0] * dt, wish_[1] * dt};
        if (const float into = -(goes[0] * faces_[0] + goes[1] * faces_[1]), most = std::max(before_by_ - kNearest, 0.0f); into > most) for (int k = 0; k < 2; k++) goes[k] += faces_[k] * (into - most);
        for (int k = 0; k < 2; k++) eye[k] += goes[k];
        const float walks = std::hypot(goes[0], goes[1]);
        float to[2] = {eye[0] - last_[0] - float(went_[0] - moved_[0]), eye[1] - last_[2] - float(went_[1] - moved_[1])};
        if (const float far = std::hypot(to[0], to[1]), more = far - (walks > 0 ? 0 : kLean); carries && seen_ && more > 0.001f) {
            // (against what stops her only so far as to find whether it still does)
            const float stopped = std::clamp(into_wall(to) / far, 0.0f, 1.0f), fast = 2.5f + (0.15f - 2.5f) * stopped, go = std::min(more, fast * std::min(dt, 0.1f)) / far;
            for (int k = 0; k < 2; k++) went_[k] += double(to[k] * go), to[k] -= to[k] * go;
        }
        for (int k = 0; k < 2; k++) at_[k * 2] = eye[k] - to[k], pull_[k] = 0; // (where she will be)
        head_is_off(head, to);
        walked_ += walks, since_stick_ = 0, carried_ = 2;
        rise(dt);
    }
    // The room is put so that the head is so far from her (the world's x and z): the room's own that give that.
    void head_is_off(const Head& head, const float off[2]) {
        const float s = std::sin(facing_), c = std::cos(facing_);
        from_[0] = head.x - (c * off[0] - s * off[1]), from_[2] = head.z + (s * off[0] + c * off[1]);
    }
    Head was_;
    bool is_led_ = false;
    float led_to_[3] = {}, quick_ = kQuick;
    float stands_ = kStanding, crouches_ = kCrouched;
    float facing_ = 0, height_ = 0, sinks_ = 0; // (and how fast that changes, m/s)
    float kept_[3] = {};
    float from_[3] = {}, at_[3] = {}, last_[3] = {}, wish_[2] = {};
    double went_[2] = {}, moved_[2] = {}; // metres: the eyes', and hers of them
    float since_stick_ = 1, carried_ = 2; // seconds: since the stick walked her, or something else moved her
    float walked_ = 0, led_ = 0, idle_ = 0, most_ = 0;
    float into_wall(const float v[2]) const { const float w = std::hypot(wall_[0], wall_[1]); return w > 0.001f ? std::max((v[0] * wall_[0] + v[1] * wall_[1]) / w, 0.0f) : 0; }

    float wall_[2] = {};                  // what she does not go through: the way into it, as long as the share of a step into it that it takes
    float faces_[2] = {}, before_by_ = 0, level_ = 0; // the screen they are before: the way it faces, how far off it is, how high
    bool before_ = false, levels_ = false;
    float pull_[2] = {};                  // m/s: how fast what is off is being made up for
    bool on_ = false, seen_ = false, held_ = false, crouched_ = false;
};

// The way a hand points over the floor, to the left as a head's yaw: `x`, `y`, `z` the room's, along its aim. Pointed nearly up or
// down it says nothing of that, and what it said before stands.
inline float hand_yaw(float x, float y, float z, float before) {
    return std::hypot(x, z) > 0.35f * std::hypot(x, y, z) ? std::atan2(-x, -z) : before;
}

// A stick as a direction to walk in: nothing near its middle, then evenly up to 1. `straight`: Comfort's; from there on the way turns
// a little faster than the stick, so that it is whole again half way to the next axis, with no step anywhere.
inline void walk_from(float x, float ahead, float straight, float out[2]) {
    const float pushed = std::hypot(x, ahead), share = pushed > FirstPerson::kDead ? std::min((pushed - FirstPerson::kDead) / (0.95f - FirstPerson::kDead), 1.0f) / pushed : 0;
    constexpr float kQuarter = 1.5707963f;
    const float way = std::atan2(x, ahead), axis = std::round(way / kQuarter) * kQuarter, off = way - axis, still = std::clamp(straight * 0.0174533f, 0.0f, 0.7f);
    const float to = axis + std::copysign(std::max(std::abs(off) - still, 0.0f) / (kQuarter / 2 - still) * (kQuarter / 2), off), go = pushed * share;
    out[0] = std::sin(to) * go, out[1] = std::cos(to) * go;
}

} // namespace iso
