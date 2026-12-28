#pragma once

// MU-TH-UR's console on the Torrens. A, near her chair, sits the player down before the monitor, behind a blink; B gets up again, to where they stood. Seated, a keyboard
// larger than hers hangs over the monitor, worked by a ray from either hand: the trigger, or A or X, presses what it is at.
// What is typed stands on the monitor (tools/recomp/runtime/muthr.c lights it), and so does what she says (mother/mind.h). It is dark while nobody sits there.

#include "mother/mind.h"
#include "render/math3d.h"
#include "scene/muthr_text.h"
#include "viewer/mother_sound.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace iso {

// What stands on the monitor: what was asked and said, and the line that is typed.
class MotherTalk {
public:
    explicit MotherTalk(std::filesystem::path folder = {}) : mind_(std::move(folder)) {}
    static constexpr size_t kLongest = 90;                              // of what is asked, so that it is whole on the monitor with some of what was said before
    static constexpr float kThinks = 1.8f, kPatience = 20, kLetter = 0.035f, kBlinks = 0.5f;
    // seconds: before she answers at the least and at the most, from letter to letter of it, and the cursor on or off

    // What she says as she comes up, and from when to when each of it appears: as long as it is heard (mother_sound.h).
    struct Part { const char* text; float from, till; };
    static constexpr Part kBoots[] = {{"MU-TH-UR\n", 0.05f, 0.3f}, {"USCSS TORRENS  MSV-7760\n\n", 0.35f, 0.9f}, {"INTERFACE READY FOR INQUIRY", 0.95f, 1.45f}};

    // Someone sits down: she wakes, and says so letter by letter; or gets up, and it is dark.
    void on(bool is) {
        if (is == on_) return;
        on_ = is, line_.clear(), said_.clear(), answer_.clear(), boots_ = is ? 0 : -1, waits_ = 0, asked_ = false, changed();
        if (is) mind_.wake(); else mind_.sleep();
    }
    bool dark() const { return !on_; }
    bool boots() const { return boots_ >= 0; }
    bool prints() const { return !answer_.empty(); }
    void ready() { if (boots()) boot(kBoots[std::size(kBoots) - 1].till); } // who types does not wait for the end of it
    void type(char c) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (busy() || c < ' ' || c > '_' || line_.size() >= kLongest || (c == ' ' && (line_.empty() || line_.back() == ' '))) return;
        line_ += c, changed();
    }
    void erase() { if (!busy() && !line_.empty()) line_.pop_back(), changed(); }
    void clear() { if (!busy()) line_.clear(), said_.clear(), changed(); }
    // True: something was asked, and she answers.
    bool enter() {
        while (!line_.empty() && line_.back() == ' ') line_.pop_back();
        if (busy() || line_.empty()) return false;
        mind_.ask(line_), said_ += "> " + line_ + "\n", line_.clear(), waits_ = 0, asked_ = true, changed();
        return true;
    }
    bool busy() const { return !on_ || boots() || asked_ || !answer_.empty(); }
    const std::string& line() const { return line_; }

    // `awake`: someone sits there, so the cursor blinks. True: the picture is another.
    bool frame(float dt, bool awake) {
        if (boots()) boot(boots_ + dt);
        else if (asked_) {
            if (waits_ += dt; !heard_) heard_ = mind_.answer();
            if (heard_ ? waits_ >= kThinks : waits_ >= kPatience) answer_ = shown(heard_ ? *heard_ : "Unable to compute."), heard_.reset(), asked_ = false, next_ = 0;
        } else if (!answer_.empty()) for (next_ -= dt; next_ <= 0 && !answer_.empty(); next_ += kLetter) {
            said_ += answer_.front(), answer_.erase(0, 1), changed();
            if (answer_.empty()) said_ += "\n\n";
        }
        blink_ = awake ? std::fmod(blink_ + dt, 2 * kBlinks) : 0;
        const bool on = blink_ < kBlinks;
        if (on != cursor_) cursor_ = on, changed_ = true;
        return std::exchange(changed_, false);
    }
    void anew() { changed_ = true; }

    // As lines: the last of them that the monitor holds.
    std::string text() const {
        if (!on_) return {};
        std::string all = said_;
        if (!busy()) all += "> " + line_ + (cursor_ ? "\x7f" : "");
        std::vector<std::string> lines = wrapped(all);
        if (lines.size() > size_t(MUTHR_ROWS)) lines.erase(lines.begin(), lines.end() - MUTHR_ROWS);
        std::string out;
        for (const std::string& l : lines) out += l + "\n";
        return out;
    }
    static std::vector<std::string> wrapped(const std::string& text) {
        std::vector<std::string> lines(1);
        for (size_t i = 0; i < text.size(); i++) {
            if (text[i] == '\n') { lines.emplace_back(); continue; }
            if (text[i] != ' ' && (i == 0 || text[i - 1] == ' ' || text[i - 1] == '\n')) { // a word that does not fit goes to the next line as a whole
                const size_t long_ = std::min(text.find_first_of(" \n", i), text.size()) - i, at = lines.back().size();
                if (at > 0 && at + long_ > size_t(MUTHR_COLUMNS) && long_ <= size_t(MUTHR_COLUMNS)) lines.emplace_back();
            }
            if (lines.back().size() >= size_t(MUTHR_COLUMNS)) { lines.emplace_back(); if (text[i] == ' ') continue; }
            lines.back() += text[i];
        }
        return lines;
    }
    // As the monitor can show it.
    static std::string shown(const std::string& text) {
        std::string out;
        for (char c : text) if (c >= 'a' && c <= 'z') out += char(c - 'a' + 'A'); else if (c >= ' ' && c <= '_') out += c;
        return out.empty() ? "NO DATA." : out;
    }

private:
    void changed() { changed_ = true, blink_ = 0; }
    void boot(float at) {
        std::string all;
        for (const Part& p : kBoots) all += std::string(p.text).substr(0, size_t(std::clamp((at - p.from) / (p.till - p.from), 0.0f, 1.0f) * float(std::string(p.text).size())));
        boots_ = at < std::end(kBoots)[-1].till ? at : -1;
        if (!boots()) all += "\n\n";
        if (all != said_) said_ = all, changed();
    }
    std::string said_, line_, answer_; // (the last: what is still to come, letter by letter)
    float waits_ = 0, next_ = 0, blink_ = 0, boots_ = -1; // (the last: seconds since she began to come up; -1: she is)
    bool on_ = false, asked_ = false, cursor_ = true, changed_ = true;
    std::optional<std::string> heard_;
    Mind mind_;
};

class Mother {
public:
    using V = gt3r::render::Vec3;
    static constexpr float kHeading = 0.7853982f;                          // to her monitor from the chair, radians to the right from z
    static constexpr float kNear = 1.4f;                                   // metres: from so far A sits down
    static constexpr float kEnters = 2.3f, kLeaves = 3.2f;                 // metres from the chair: in her room, and out of it again (its door is at 2.6)
    static constexpr float kClose = 0.13f, kOpen = 0.3f, kMost = 1.0f;     // seconds: the blink's, and the longest that the game is waited for in it
    static V seat() { return {-23.22f, 8.80f, 7.61f}; }                    // the eyes there, 1.2 m over the floor
    static V feet() { return {seat().x, 7.61f, seat().z}; }
    static V beside() { return {-23.42f, 7.62f, 6.42f}; }                  // where the debug panel puts the player: a place of the level's own ways, 1.2 m from the chair
    static constexpr float kBeside = 0.33f;                                // to her monitor from there
    // The keyboard: its middle from the eyes, that far up, and as wide; it faces them. (The monitor's top is 9 degrees under them, the wall 2.1 m away, and the keyboard's lower edge
    // 4 degrees under them.)
    static constexpr float kAhead = 0.9f, kUp = 0.15f, kWidth = 0.9f;
    static constexpr int kColumns = 11, kRows = 5, kKey = 112, kWide = kColumns * kKey, kHigh = kRows * kKey; // pixels
    static constexpr int kErase = 8, kEnter = 13, kClear = 12;
    static constexpr float kPull = 0.6f, kLoose = 0.35f; // a trigger presses, and is ready again

    struct Key { int column, row, wide; const char* name; int is; };
    static const std::vector<Key>& keys() {
        static const std::vector<Key> all = [] {
            std::vector<Key> k;
            static const char* const rows[] = {"1234567890", "QWERTYUIOP-", "ASDFGHJKL", "ZXCVBNM,.?'"};
            static char names[128][2];
            for (int r = 0; r < 4; r++) for (int c = 0; rows[r][c]; c++) { const char l = rows[r][c]; names[int(l)][0] = l, k.push_back({c, r, 1, names[int(l)], l}); }
            for (const Key& one : {Key{10, 0, 1, "DEL", kErase}, Key{9, 2, 2, "ENTER", kEnter}, Key{1, 4, 7, "SPACE", ' '}, Key{8, 4, 3, "CLEAR", kClear}}) k.push_back(one);
            return k;
        }();
        return all;
    }

    // The keyboard's picture, premultiplied RGBA; `lit`: as a key is that is pointed at.
    static std::vector<uint8_t> picture(bool lit) {
        std::vector<uint8_t> all(size_t(kWide * kHigh) * 4);
        const uint8_t none[4] = {0, 6, 3, 150}, ground[4] = {6, 30, 16, 235}, edge[4] = {50, 140, 82, 255}, green[4] = {110, 255, 165, 255}, full[4] = {70, 215, 120, 255}, dark[4] = {0, 18, 8, 255};
        for (size_t i = 0; i < all.size(); i += 4) std::copy_n(none, 4, &all[i]);
        for (const Key& k : keys()) {
            const int x0 = k.column * kKey + 5, y0 = k.row * kKey + 5, x1 = (k.column + k.wide) * kKey - 5, y1 = (k.row + 1) * kKey - 5;
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
                const int in = std::min({x - x0, y - y0, x1 - 1 - x, y1 - 1 - y}), corner = std::min(x - x0, x1 - 1 - x) + std::min(y - y0, y1 - 1 - y);
                if (corner >= 6) std::copy_n(in < 3 || corner < 9 ? edge : lit ? full : ground, 4, &all[size_t(y * kWide + x) * 4]);
            }
            const int letters = int(std::string(k.name).size()), dot = letters == 1 ? 9 : 5;
            int x = (x0 + x1 - (letters * 6 - 1) * dot) / 2;
            for (const char* c = k.name; *c; c++, x += 6 * dot) muthr_letter(all.data(), kWide, x, (y0 + y1 - 7 * dot) / 2, dot, *c, lit ? dark : green);
        }
        return all;
    }
    static int key_at(float u, float v) { // 0..1 from the picture's left and top; -1: none
        const float x = u * kColumns, y = v * kRows;
        const std::vector<Key>& all = keys();
        for (size_t i = 0; i < all.size(); i++) if (x >= float(all[i].column) && x < float(all[i].column + all[i].wide) && y >= float(all[i].row) && y < float(all[i].row + 1)) return int(i);
        return -1;
    }

    // Where the keyboard is in the game's world: its middle, and the ways to its right and its top.
    struct Board { V middle, right, up; };
    static Board board() {
        const float s = std::sin(kHeading), c = std::cos(kHeading), up = std::sin(kUp), level = std::cos(kUp);
        return {seat() + V{s * level, up, c * level} * kAhead, {c, 0, -s}, {-s * up, level, -c * up}};
    }

    explicit Mother(const std::filesystem::path& folder = {}) : talk_(folder), sound_(folder) {}

    // The game says that its monitor is on (its picture came), or is not there.
    void monitor(bool is) { if (!(is_ = is)) leave_at_once(); talk_.anew(); }
    bool is() const { return is_; }
    void anew() { talk_.anew(); } // the level was loaded again, and its textures

    // The buttons (as SDL numbers them) before anyone else has them: A sits down, B gets up; seated, none is the game's but what opens its menu.
    // `ours`: time goes on and no panel is open; else they are not looked at.
    void buttons(uint32_t& held, bool ours) {
        const uint32_t pressed = held & ~was_;
        was_ = held;
        if (!ours) { clicks_[0] = clicks_[1] = false; return; }
        if (state_ == Away && offers_ && pressed & 1) begins(ToSeat);
        if (state_ == Sits && pressed & 2) begins(ToBack);
        clicks_[0] = held & 4, clicks_[1] = held & 1;
        constexpr uint32_t kMenu = 1u << 4 | 1u << 6;
        if (state_ != Away) mine_ |= held & ~kMenu;
        mine_ &= held, held &= ~mine_; // (and what was pressed here stays ours until it is let go of)
    }

    // To her from anywhere on the ship, behind a blink (the debug panel). `eyes`, `body`: where they are.
    void fetch(const V& eyes, const V& body) {
        if (!is_ || state_ != Away) return;
        back_[1] = beside(), back_[0] = beside() + V{0, eyes.y - body.y, 0}, fetched_ = true, begins(ToBack);
    }

    // Once a frame, before the eyes are put anywhere. `may`: the player stands or walks, and nothing else has them; `eyes`, `body`: where they are.
    void frame(float dt, bool may, const V& eyes, const V& body) {
        const auto far = [](const V& a, const V& b) { return gt3r::render::length(a - b); };
        turns_ = false;
        if (const float off = std::hypot(eyes.x - feet().x, eyes.z - feet().z), up = eyes.y - feet().y; state_ == Away) {
            if (!in_ && is_ && off < kEnters && up > 0 && up < 2.5f) in_ = true, sound_.on(true), sound_.enters();
            else if (in_ && (off > kLeaves || up < 0 || up > 2.5f)) in_ = false, sound_.on(false);
        }
        offers_ = is_ && state_ == Away && may && std::hypot(eyes.x - seat().x, eyes.z - seat().z) < kNear;
        switch (state_) {
        case Away: light_ = std::min(light_ + dt / kOpen, 1.0f); break;
        case ToSeat: case ToBack:
            if ((light_ -= dt / kClose) > 0) break;
            light_ = 0, waits_ = still_ = 0, nearest_ = 1e9f;
            if (state_ == ToSeat) back_[0] = eyes, back_[1] = body, turns_ = true;
            state_ = state_ == ToSeat ? AtSeat : AtBack, turns_ |= fetched_;
            break;
        case AtSeat: case AtBack:
            // (The game takes her there by 0.3 m a step, 11 m a second, and the ship is long: fetched, she is waited for as long as she comes nearer.)
            waits_ += dt, still_ += dt;
            if (const float off = far(body, stands()); fetched_ && off < nearest_ - 0.05f) nearest_ = off, still_ = 0;
            if ((fetched_ ? still_ : waits_) < kMost && (waits_ < 0.1f || far(body, stands()) > 0.05f)) break;
            std::printf("mother: %s after %.2f s, %.2f m off\n", state_ == AtSeat ? "seated" : fetched_ ? "beside her" : "up", double(waits_), double(far(body, stands())));
            state_ = state_ == AtSeat ? Sits : Away, talk_.on(state_ == Sits), sound_.boots(state_ == Sits), fetched_ = false;
            break;
        case Sits: light_ = std::min(light_ + dt / kOpen, 1.0f); break;
        }
    }
    bool on() const { return state_ == AtSeat || state_ == Sits || (state_ == ToBack && !fetched_) || state_ == AtBack; } // the eyes are led, and she is kept where she is
    bool sits() const { return state_ == Sits; }
    bool entered() const { return in_; } // someone is in her room
    bool offers() const { return offers_; }
    bool turns() const { return turns_; }        // this frame the eyes are to be turned to the monitor: that way
    float heading() const { return fetched_ ? kBeside : kHeading; }
    float light() const { return light_; }
    V leads() const { return state_ == AtBack ? back_[0] : seat(); }
    V stands() const { return state_ == AtBack ? back_[1] : feet(); }
    void leave_at_once() { state_ = Away, light_ = 1, offers_ = fetched_ = false, at_[0] = at_[1] = -1, in_ = false, talk_.on(false), sound_.on(false); }

    // A hand's ray against the keyboard, all in the room's space: its middle, the way to its right and top (length 1). `trigger`: 0..1. What it does is done here.
    struct Ray { bool is = false; V end; int key = -1; bool pressed = false; };
    Ray hand(int h, bool there, const V& from, const V& along, float trigger, const Board& at) {
        using namespace gt3r::render;
        Ray r;
        const bool down = there && (trigger > (down_[h] ? kLoose : kPull) || clicks_[h]), pressed = down && !down_[h];
        down_[h] = down, at_[h] = -1;
        if (!there || state_ != Sits) return r;
        const V face = cross(at.right, at.up);
        const float into = dot(along, face), high = kWidth * kHigh / kWide;
        if (std::abs(into) < 0.05f) return r;
        const float far = dot(at.middle - from, face) / into;
        if (far <= 0 || far > 3) return r;
        const V on = from + along * far - at.middle;
        const float u = dot(on, at.right) / kWidth + 0.5f, v = 0.5f - dot(on, at.up) / high;
        if (u < 0 || u >= 1 || v < 0 || v >= 1) return r;
        r = {true, from + along * far, key_at(u, v), false}, at_[h] = r.key;
        if (pressed && r.key >= 0) sound_.key(keys()[size_t(r.key)].wide > 1), r.pressed = press(keys()[size_t(r.key)].is);
        return r;
    }
    // A key of the keyboard's.
    bool press(int is) {
        if (state_ != Sits || !(is == kErase || is == kClear || is == kEnter || (is >= ' ' && is < 127))) return false;
        if (talk_.boots()) talk_.ready(), sound_.boots(false);
        if (is == kErase) talk_.erase();
        else if (is == kClear) talk_.clear();
        else if (is == kEnter) { if (talk_.enter()) std::printf("mother: asked\n"); }
        else talk_.type(char(is));
        return true;
    }
    // True: the monitor's picture is another, and `rgba` has it.
    bool shows(float dt, std::vector<uint8_t>& rgba) {
        if (!is_) return false;
        const bool other = talk_.frame(dt, state_ == Sits);
        sound_.prints(talk_.prints());
        if (!other) return false;
        rgba.assign(size_t(MUTHR_WIDTH * MUTHR_HEIGHT) * 4, 0);
        if (!talk_.dark()) muthr_picture(rgba.data(), talk_.text().c_str());
        else for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
        return true;
    }
    const MotherTalk& talk() const { return talk_; }
    MotherSound& sound() { return sound_; }

private:
    enum State { Away, ToSeat, AtSeat, Sits, ToBack, AtBack };
    void begins(State s) { state_ = s, offers_ = false; }
    State state_ = Away;
    bool is_ = false, offers_ = false, turns_ = false, fetched_ = false, in_ = false, down_[2] = {}, clicks_[2] = {};
    uint32_t was_ = 0, mine_ = 0;
    float light_ = 1, waits_ = 0, still_ = 0, nearest_ = 0;
    int at_[2] = {-1, -1};
    V back_[2];
    MotherTalk talk_;
    MotherSound sound_;
};

} // namespace iso
