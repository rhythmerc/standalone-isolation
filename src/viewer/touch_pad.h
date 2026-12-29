#pragma once

// A headset's controllers as the gamepad the game expects. They have no D-pad and no Back, so Menu stands in: a tap is Start,
// held it is Back; held, the right stick is the D-pad and its click opens our own panel. docs/QUEST.md has the whole list.

#include <cstdint>
#include <cstdlib>

namespace iso {

struct Pad { int16_t axes[6] = {}; uint32_t buttons = 0; }; // SDL's axes and buttons, by their numbers

class TouchPad {
public:
    enum Button : uint32_t { Back = 1u << 4, Start = 1u << 6, RightClick = 1u << 8, Up = 1u << 11, Down = 1u << 12, Left = 1u << 13, Right = 1u << 14, RightGrip = 1u << 10 };

    // What the controllers have now, made what the game is to be told. plays: she is walked about, and no menu is open. True: open or close the panel.
    bool frame(Pad& pad, double seconds, bool plays = false) {
        // (The right grip is the hand's, which takes hold of things: it does not bring up the motion tracker. In a menu it is the shoulder button it was; one closed before that is let go of first.)
        gripped_ = (pad.buttons & RightGrip) && (plays || gripped_);
        if (gripped_) pad.buttons &= ~uint32_t(RightGrip);
        const bool menu = pad.buttons & Start, click = pad.buttons & RightClick;
        bool panel = false;
        if (menu && !held_) since_ = seconds, used_ = false;
        if (!menu && held_ && !used_ && seconds - since_ < kHeld) tap_until_ = seconds + kTap;
        pad.buttons &= ~uint32_t(Start);
        if (menu) {
            const int x = pad.axes[2], y = pad.axes[3];
            pad.axes[2] = pad.axes[3] = 0;
            pad.buttons &= ~uint32_t(RightClick);
            if (click && !clicked_) panel = used_ = true;
            if (std::abs(x) > kPushed || std::abs(y) > kPushed) {
                used_ = true;
                pad.buttons |= std::abs(x) > std::abs(y) ? (x > 0 ? Right : Left) : (y > 0 ? Down : Up);
            }
            if (!used_ && seconds - since_ >= kHeld) pad.buttons |= Back;
            lent_ = true;
        } else if (lent_) { // the right stick stays the modifier's until it is let go
            lent_ = click || std::abs(int(pad.axes[2])) > kRest || std::abs(int(pad.axes[3])) > kRest;
            if (lent_) pad.axes[2] = pad.axes[3] = 0, pad.buttons &= ~uint32_t(RightClick);
        }
        if (seconds < tap_until_) pad.buttons |= Start;
        held_ = menu, clicked_ = click;
        return panel;
    }

private:
    static constexpr double kHeld = 0.4, kTap = 0.12; // seconds; (a tap lasts some of the game's frames)
    static constexpr int kPushed = 16000, kRest = 8000;
    double since_ = 0, tap_until_ = 0;
    bool held_ = false, used_ = false, clicked_ = false, lent_ = false, gripped_ = false;
};

} // namespace iso
