#pragma once

// A film the game plays with the player's head, told with a blink: its first look is kept, still, while what it is about
// happens; the eyes close; the game goes through the rest of it in the dark, faster; they open as the player stands there.

#include <algorithm>

namespace iso {

class Blink {
public:
    enum State { Open, Held, Closing, Dark, Opening };
    static constexpr float kClose = 0.18f, kOpen = 0.35f, kFast = 8; // seconds; how many times as fast the game goes in the dark
    static constexpr float kMost = 15;                               // seconds in the dark: then the eyes open on whatever there is

    // The film's first look has come.
    void hold() { if (state_ == Open) state_ = Held, since_ = 0; }
    // What it was kept for is done.
    void close() { if (state_ == Held) state_ = Closing, since_ = 0; }
    // Once a frame; `own`: the player looks out of her own eyes again. True: the look changed at once (as nothing was to be seen).
    bool frame(float dt, bool own) {
        since_ += dt;
        const State before = state_;
        if (own && state_ != Open && state_ != Opening) { // (control has come: in the dark, or with no blink before it)
            if (state_ == Dark) state_ = Opening, since_ = 0;
            else if (state_ == Held) state_ = Open;
        }
        if (state_ == Closing && since_ >= kClose) state_ = Dark, since_ = 0;
        else if (state_ == Dark && since_ >= kMost) state_ = Opening, since_ = 0;
        else if (state_ == Opening && since_ >= kOpen) state_ = Open;
        return state_ != before && (state_ == Opening || (before == Held && state_ == Open));
    }
    void reset() { state_ = Open; }

    State state() const { return state_; }
    bool holds() const { return state_ == Held || state_ == Closing; }
    // How much is seen: 1, less as the lids go.
    float light() const { return state_ == Closing ? std::max(1 - since_ / kClose, 0.0f) : state_ == Dark ? 0 : state_ == Opening ? std::min(since_ / kOpen, 1.0f) : 1; }
    float clock() const { return state_ == Dark ? kFast : 1; }

private:
    State state_ = Open;
    float since_ = 0;
};

// Something the game moves (a lid): has it moved, and come to rest?
class Moved {
public:
    void frame(float dt, bool moves) {
        if (moves) moved_ += dt + still_, still_ = 0; // (the game's frames are fewer than the headset's)
        else if (moved_ > 0 && (still_ += dt) > 0.3f && moved_ < 0.5f) moved_ = still_ = 0; // (no more than set in place)
    }
    bool done() const { return moved_ >= 0.5f && still_ > 0.3f; }
    void reset() { moved_ = still_ = 0; }
private:
    float moved_ = 0, still_ = 0;
};

} // namespace iso
