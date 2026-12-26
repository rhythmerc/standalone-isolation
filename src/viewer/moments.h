#pragma once

// What the player does with her own hands where the game has a button and an animation, and the scenes told with a blink:
// docs/VR_MOMENTS.md. Between the headset's loop (viewer.cpp) and what it draws.

#include "render/level_renderer.h"
#include "viewer/blink.h"
#include "viewer/card.h"
#include "viewer/first_person.h"
#include "viewer/glow.h"
#include "viewer/lever.h"
#include "viewer/screen.h"
#include "viewer/swing.h"
#include "viewer/things.h"
#include "viewer/touch_button.h"
#include "viewer/veil.h"

#include <array>
#include <deque>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace iso {

class Moments {
public:
    // A frame of the game's, before it is used: the look kept while a scene is told with a blink is put in place of its own.
    void scene(LiveFrame& frame, const LiveLists& lists, const Comfort& comfort) {
        const bool own = frame.flags & LIVE_FIRST_PERSON;
        const std::string level = frame.level;
        terminal_ = frame.terminal;
        if (frame.flags & LIVE_SCREEN && own) off_ = 0.3f, off_at_ = {frame.use[0], frame.use[1], frame.use[2]};
        eye_ = {frame.eye[0], frame.eye[1], frame.eye[2]};
        presses_ = frame.button && own && !(frame.flags & LIVE_FAR), far_ = frame.button && own && (frame.flags & LIVE_FAR), icon_ = {frame.button_at[0], frame.button_at[1], frame.button_at[2]};
        // Another level, or a save loaded: all of it anew. (Whatever is said of loads: she is in her pod only as the game begins.)
        const bool pod = !own && level.starts_with("Production/BSP_Torrens") && std::hypot(frame.eye[0] - 2.69f, frame.eye[1] - 8.02f, frame.eye[2] - 12.53f) < 0.03f;
        if (changes_) loads_ = frame.loads; // (the game makes her anew for that; it is no load)
        stands_there_ = own && frame.shade < 0.95f && frame.eye[1] - frame.body[1] > 0.5f, fades_ &= frame.shade > 0;
        if (level != level_ || frame.loads != loads_ || (pod && woke_ && up_)) {
            std::printf("moment: begun anew, load %u\n", frame.loads);
            const bool still = skips_ && level == level_; // (the level is there first, and then begins again at its start)
            begin(), level_ = level, loads_ = frame.loads;
            if (still || (!unseen_.empty() && level.starts_with(unseen_))) { // (its opening scene goes by behind shut eyes, faster: what it does to the game is done all the same)
                woke_ = lay_ = keeps_ = skips_ = true, steady_ = 0, blink_.early(false), blink_.hold(60), blink_.close(), turned_ = 0, unseen_.clear();
                std::printf("moment: its opening not seen\n");
            }
        }
        up_ |= own;
        std::copy_n(frame.pickups, LIVE_PICKUPS, near_her_.begin());
        if (frame.held.is != carries_.is || frame.held.lit != carries_.lit || frame.held.count != carries_.count) std::printf("moment: she has %u flares%s\n", frame.held.count, !frame.held.is ? "" : frame.held.lit ? ", one lit in her hand" : ", one in her hand");
        carries_ = frame.held;
        while (!asks_.empty() && int32_t(carries_.did - asks_.front().number) >= 0) asks_.pop_front();
        veil_.scene(frame.shade, own, frame.body, frame.eye[1] - frame.body[1]);
        // Waking in the first level: she lies looking up through the glass of her pod, it opens, and she climbs out.
        if (!own && comfort.blink && !woke_ && blink_.state() == Blink::Open && pod) { // (come to rest there)
            woke_ = true, up_ = false, blink_.hold(), blink_.early(true), lid_.reset(), first_ = frame, moving_ = false, turned_ = 0;
            rise_ = 0, rises_ = 1.5f, veil_.open(); // (out of the black before it; the game's own, in and out and in again, stand for her lids, and are not seen)
            std::printf("moment: the pod, its first look kept\n");
        }
        // The second level: she comes to on a floor, on her side, in smoke, and gets up. Lying is kept, and the game's own heavy lids; as she stirs the eyes
        // shut, and open once she stands.
        const bool floor = !own && level.starts_with("Production/HAB_Airport") && std::hypot(frame.eye[0] + 95.112f, frame.eye[1] - 15.630f, frame.eye[2] + 55.960f) < 0.05f;
        if (comfort.blink && !lay_ && blink_.state() == Blink::Open && floor) {
            lay_ = lies_ = true, blink_.hold(), blink_.early(false), lid_.reset(), first_ = frame, moving_ = false, turned_ = 0, veil_.open();
            std::printf("moment: on the floor, her first look kept\n");
        }
        // Getting dressed: she opens the locker with her name on it, where the crew's rooms are. Her own eyes are kept as it opens; shut;
        // and open as she stands there dressed.
        const bool there = std::hypot(frame.body[0] - 30.9f, frame.body[2] - 9.0f) < 2.5f;
        if (!own && was_first_ && comfort.blink && !dressed_ && there && !stays_ && blink_.state() == Blink::Open && level.starts_with("Production/BSP_Torrens")) {
            dressing_ = keeps_ = true, opens_ = 0, blink_.hold(), blink_.early(false), lid_.reset(), moving_ = false, turned_ = 0;
            std::printf("moment: the locker, her own eyes kept\n");
        }
        // A suit put on or taken off at its locker, whose lever was pulled: the game's own go at it is not seen at all.
        if (!own && was_first_ && pulled_ > 0 && !keeps_ && blink_.state() == Blink::Open) {
            keeps_ = changes_ = true, pulled_ = 0, blink_.early(false);
            if (comfort.blink) blink_.hold(), blink_.close(), turned_ = 0;
            std::printf("moment: the suit, eyes shut\n");
        }
        was_first_ = own;
        if (!blink_.holds() || changes_ || skips_) return;
        for (uint32_t i = 0; i < frame.changed; i++) if (const uint32_t what = lists.changed[i].first; blink_.state() == Blink::Held && !lies_) moving_ |= dressing_ ? what == kLocker[0] || what == kLocker[1] : what == kPodGlass;
        if (dressing_) return;
        // (however it goes: once she has sat up, or turned well away, there is nothing more to wait for)
        if (std::hypot(frame.eye[0] - first_.eye[0], frame.eye[1] - first_.eye[1], frame.eye[2] - first_.eye[2]) > (lies_ ? 0.06f : 0.25f)) turned_ = 1;
        std::memcpy(frame.view, first_.view, sizeof frame.view);
        std::memcpy(frame.eye, first_.eye, sizeof frame.eye);
        frame.field = first_.field;
    }

    // Once a frame; `own`: the game shows what her own eyes see. True: what is seen has changed at once.
    // `film`: there is no world to be seen.
    bool frame(float dt, bool own, bool film = false) {
        film_shown_ = film;
        if (skips_) steady_ = own && !film ? steady_ + dt : 0, own = steady_ > 2; // (she may be herself a moment before it begins, and before a film in it)
        film &= !skips_;
        if (changes_ && own) own = stands_there_; // (she is herself a while before she is where she will stand, and the game's picture black for longer)
        if (film) { if ((film_ += dt) > 1) rise_ = -0.5f, rises_ = 0.8f; } // (after one the world comes out of the dark, once it has settled)
        else film_ = 0, rise_ += dt;
        if (blink_.state() == Blink::Held) {
            lid_.frame(dt, moving_), moving_ = false;
            if (dressing_ && (opens_ += dt) > 3) turned_ = 1; // (whether its door was seen to move or not)
            if (lid_.done() || turned_) blink_.close(), std::printf("moment: %s is open; eyes shut\n", dressing_ ? "the locker" : lies_ ? "she gets up; the way" : "the pod");
        }
        veil_.frame(dt, (woke_ && !up_) || keeps_ || fades_ || (blink_.state() != Blink::Open && !(lies_ && blink_.state() == Blink::Held)) || blink_.hurries());
        const Blink::State before = blink_.state();
        const bool cut = blink_.frame(dt, own);
        if (before == Blink::Closing && blink_.state() == Blink::Dark && !dressing_ && !changes_ && !skips_ && !lies_ && !own) stands_ = keeps_ = true;
        if (before == Blink::Dark && blink_.state() == Blink::Opening) lies_ = false, std::printf("moment: eyes open\n");
        if (keeps_ && (own || (blink_.state() != Blink::Held && blink_.state() != Blink::Closing && !blink_.hurries()))) {
            std::printf("moment: the game is done, %.1f s after the eyes shut\n", double(blink_.hurried()));
            keeps_ = skips_ = false;
            if (changes_) back_ = own, changes_ = false, fades_ = true, lever_.clear(), door_.clear();
            if (dressing_) back_ = own, dressed_ = before != Blink::Held, dressing_ = false;
        }
        const bool hides = film ? false : blink_.light() < 1 || blink_.hurries() || (own && veil_.light() < 0.5f);
        interface_ = film ? 1 : hides ? 0 : std::min(interface_ + dt / 0.25f, 1.0f);
        // The card is in: the game's own go at it, seen with her own eyes, until it gives them back.
        if (card_.state() == CardReader::In) {
            if (!own) scripted_ = true;
            if (own && (scripted_ || card_.since() > 2.5f)) {
                std::printf("moment: the card, %s after %.1f s\n", scripted_ ? "done with" : "not taken", double(card_.since()));
                if (!slots_phone_) used_.insert(slot_);
                else spent_ = slot_;
                back_ = scripted_, card_.done(), stays_ = scripted_ = false;
            } else if (card_.since() > 20) card_.done(), stays_ = scripted_ = false;
        }
        else if (was_own_ && !own && slot_ >= 0 && !slots_phone_) used_.insert(slot_); // (done with the button)
        was_own_ = own;
        press_ -= dt, pulled_ -= dt;
        if (pulled_ <= 0 && pulled_ + dt > 0) lever_.clear(), door_.clear(); // (the game did not hear: it can be pulled again)
        return cut;
    }

    // The player's own eyes are kept though the game looks from elsewhere.
    bool stays() const { return stays_ || keeps_; }
    // She is in her pod yet, whose arms are not to be seen at work.
    bool in_pod() const { return woke_ && !up_; }
    // Her card is in something, or on its way: the game has its own camera and arms at it, she keeps her eyes and so her hands.
    // Her own eyes are kept while the game already moves her: her hands are the player's until they shut.
    bool keeps_hands() const { return keeps_ && !stands_ && blink_.state() != Blink::Dark; }
    bool at_card() const { return stays_; }
    // Once: she is to be seen from where she will stand, before the game has her there (the first level's pod).
    struct Standing { float body[3], heading; };
    const Standing* stands() { static constexpr Standing kByThePod{{3.489f, 7.622f, 10.927f}, -2.988f}; return std::exchange(stands_, false) ? &kByThePod : nullptr; }
    // How much of the game's interface is shown: none until the eyes are open and the game is done.
    float interface() const { return interface_; }
    // True once, as they are done with: she is to come to where they are.
    bool came_back() { return std::exchange(back_, false); }
    float light() const { const float r = std::clamp(rise_ / rises_, 0.0f, 1.0f); return blink_.light() * r * r * (3 - 2 * r) * veil_.light(); }
    // A level has begun, and she is not yet where she will stand: her eyes are put anew each frame, and nothing is seen.
    bool settling() const { return veil_.settling(); }
    float clock() const { return blink_.clock(); }
    bool dark() const { return blink_.state() == Blink::Dark; }
    bool holds() const { return blink_.holds(); }
    // The pickups that a hand takes, so that nothing else of the game's asks for them (LiveHead::picks).
    const std::array<uint32_t, LIVE_PICKUPS>& picks() const { return picked_; }
    // What the game is to do with what she carries (LiveHead::ask), and whether a hand has a flare: the triggers are not the game's then.
    LiveAsk ask() const { LiveAsk none{}; none.number = carries_.did; return asks_.empty() ? none : asks_.front(); }
    bool has_flare() const { return (flare_ >= 0 && landing_ < 0) || swaps_ >= 0 || flare_near_; }
    bool games_flare() const { return flares_ && (carries_.is || flare_ >= 0 || !asks_.empty()); } // the game believes one is in her hand, or is about to
    void give_flare() { asks(ASK_GIVE), asks(ASK_HOLD); }
// --orders "flare": the right hand lights the one it has, and throws it. "drop": lets it fall; "unlit": throws it as it is; "back": brings it to her chest; "take": first picks up the nearest one that lies about; a number: holds it for so many seconds.
    void try_flare(bool lit, float until, bool back, bool take, bool drop, float tilts = 0) { flare_tilts_ = tilts; flare_acts_ = 0, flare_drops_ = drop, flare_lights_ = lit, flare_until_ = until, flare_back_ = back, flare_takes_ = take; }
    // The game's button, pressed for her; and those it is not to hear of, as a hand is busy with something of ours.
    bool presses() const { return press_ > 0 && press_ < kPress; }
    // The nearest thing that takes her card, and whether that is in it: what the game's button does there it does by the card alone.
    struct CardThing { bool is = false, in = false; gr::Vec3 at; };
    const CardThing& card_thing() const { return takes_; }
    // How much what is pointed at glows now; `use`: what of the game's that is (LIVE_USES).
    float glow(float dt, uint32_t use) { glow_.frame(dt, card_.state() == CardReader::In ? -1 : at_belt_[0] || at_belt_[1] ? 1 << 21 : aimed_ || things_.shows_any() ? 1 << 20 : int(use) - 1); return glow_.now(); }
    // And what has to be found (Look::cue).
    float cue() const { return cue_.now(); }
    bool busy(int hand) const { return things_.held(hand) >= 0 || things_.near(hand) >= 0 || card_.holder() == hand || lever_.takes(hand) || door_.takes(hand) || (card_.state() == CardReader::Ready && (near_[hand] || to_card_[hand])); }

    struct Hand { bool is = false; Stand at; float trigger = 0, grip = 0; gr::Vec3 from, along; bool press = false; }; // OpenXR's grip, in the game's world; its aim: from where, and which way
    struct Buzz { int hand = -1; float strength = 0, seconds = 0; const char* sound = nullptr; }; // sound: one of the game's own, by its event; it may come without a hand
    // Her hands and what they do, before the level is drawn. `free`: she is in control. The strongest buzz to be felt.
    Buzz hands(LevelRenderer& level, float dt, const Hand (&given)[2], const gr::Vec3& eye, const gr::Vec3& looks, bool free, bool shown, const Comfort& comfort) {
        Hand hand[2] = {given[0], given[1]};
        // A fist round a handle: the handle leans ahead of it, its thumb's side first. So the hand is tipped back about it from OpenXR's grip.
        for (Hand& h : hand) if (h.is) {
            const float lean = comfort.hand_lean * 0.0174533f, c = std::cos(lean), s = std::sin(lean);
            const gr::Vec3 y = h.at.y, z = h.at.z;
            h.at.y = y * c + z * s, h.at.z = z * c - y * s;
        }
        level.elsewhere.clear();
        Buzz buzz;
        const auto& slots = level.card_slots();
        takes_ = {};
        if (float nearest = 5; comfort.cards) for (size_t i = 0; i < slots.size(); i++) {
            if (used_.contains(int(i)) || (!slots[i].phone && !level_.starts_with("Production/BSP_Torrens"))) continue;
            if (const float away = gr::length(slots[i].at - eye); away < nearest) nearest = away, takes_ = {true, false, slots[i].at};
        }
        if (stays_ && slot_ >= 0 && size_t(slot_) < slots.size()) takes_ = {true, true, slots[size_t(slot_)].at};
        if (card_.state() == CardReader::Away || card_.state() == CardReader::Ready) { // the nearest slot
            int best = -1;
            float nearest = 1.4f;
            for (size_t i = 0; i < slots.size(); i++) {
                if (std::abs(slots[i].at.y - eye.y) > 1.2f || used_.contains(int(i))) continue;
                // (a console is known to take the card only in the first level: hers, by the pod she wakes in)
                if (!slots[i].phone && !level_.starts_with("Production/BSP_Torrens")) continue;
                if (const float away = std::hypot(slots[i].at.x - eye.x, slots[i].at.z - eye.z); away < (int(i) == slot_ ? nearest : std::min(nearest, 1.25f)) && int(i) != spent_) nearest = away, best = int(i);
                else if (int(i) == spent_ && away > 1.8f) spent_ = -1; // (just saved at: again once she has been away)
            }
            here_ = best >= 0 && (best == slot_ || !card_.flies());
            if (here_ && best != slot_) std::printf("moment: a slot for the card at %.2f %.2f %.2f\n", double(slots[size_t(best)].at.x), double(slots[size_t(best)].at.y), double(slots[size_t(best)].at.z));
            if (here_) slot_ = best;
            else if (!card_.flies() && card_.state() == CardReader::Away) slot_ = -1; // (it is drawn until it is back with her)
        }
        const gr::Vec3 level_look = gr::normalize(gr::Vec3{looks.x, 0, looks.z + (std::abs(looks.x) + std::abs(looks.z) < 0.01f ? 1.0f : 0.0f)});
        card_.chest(eye - level_look * 0.15f - gr::Vec3{0, 0.38f, 0});
        const bool near = comfort.cards && here_ && slot_ >= 0 && size_t(slot_) < slots.size() && (free || stays_);
        if (near) {
            const auto& s = slots[size_t(slot_)];
            slots_phone_ = s.phone;
            card_.slot({s.at, s.up, s.left, s.into});
        }
        if (acts_ >= 0) act(hand, dt);
        flares_ = comfort.flares && comfort.things && comfort.hands;
        if (flare_acts_ >= 0) act_flare(hand, dt, eye, level_look);
        CardReader::Hand holds[2];
        aimed_ = false;
        for (int h = 0; h < 2; h++) {
            near_[h] = hand[h].is && card_.state() == CardReader::Ready && gr::length(hand[h].at.at - card_.card().at) < 0.16f;
            to_card_[h] = hand[h].is && card_.state() == CardReader::Ready && !near_[h] && points_at_card(hand[h].from, hand[h].along, eye, h);
            aimed_ |= near_[h] || to_card_[h];
            holds[h] = {hand[h].is, hand[h].at, hand[h].grip, near_[h] || to_card_[h]}; // (what glows is what a grip takes)
        }
        const CardReader::Said said = card_.frame(dt, near, holds);
        if (said.buzz > 0) buzz = {said.hand, 0.08f + 0.22f * said.buzz, 0.03f};
        if (said.click) buzz = {said.hand < 0 ? card_.holder() : said.hand, said.in ? 0.8f : 0.4f, said.in ? 0.06f : 0.025f};
        if (said.in) press_ = kPress + 0.12f, stays_ = true, scripted_ = false, std::printf("moment: the card is in\n");
        if (slot_ >= 0 && size_t(slot_) < slots.size() && (comfort.cards || card_.state() != CardReader::Away)) {
            const Stand c = card_.card();
            const float rows[12] = {c.x.x, c.y.x, c.z.x, c.at.x, c.x.y, c.y.y, c.z.y, c.at.y, c.x.z, c.y.z, c.z.z, c.at.z};
            if (card_.shown() > 0) for (const int place : slots[size_t(slot_)].cards) {
                LevelRenderer::Elsewhere e;
                e.place = place, e.opacity = card_.shown(), e.glows = aimed_;
                std::copy_n(rows, 12, e.rows);
                level.elsewhere.push_back(e);
            }
        }
        if (const int took = things(level, dt, hand, eye, level_look, free && comfort.things, comfort.hand_size); took && buzz.hand < 0) buzz = {took >> 1, 0.35f, 0.02f};
        if (const int there = std::exchange(at_chest_, 0)) buzz = {there >> 1, 1.0f, 0.1f};
        if (lights_ >= 0) buzz = {std::exchange(lights_, -1), 0.7f, 0.12f};
        if (const int touched = screen(level, dt, hand, eye, free && comfort.hands, comfort.hand_size); touched && buzz.hand < 0) buzz = {touched - 1, 0.5f, 0.025f};
        if (const Buzz b = lever(level, dt, hand, eye, free); b.hand >= 0 && buzz.hand < 0) buzz = b; else buzz.sound = b.sound;
        if (const Buzz b = button(level, dt, hand, eye, free, comfort.hand_size); b.hand >= 0 && buzz.hand < 0) buzz = b;
        const float quick = 1 - std::exp(-dt / 0.04f);
        for (int h = 0; h < 2; h++) {
            const bool has = card_.holder() == h;
            const Stand at = has ? card_.holding() : hand[h].at;
            HandPose& to = level.hands[h];
            to.is = shown && comfort.hands && hand[h].is;
            to.size = comfort.hand_size;
            to.at = at.at + (has ? gr::Vec3{} : screen_.back(h) + faces_ * button_.back(h)), to.ahead = at.y * -1.0f, to.thumb = at.z * -1.0f;
            const bool pulls = lever_.holder() == h;
            if (pulls) { // round the bar, whichever way it was taken
                const gr::Vec3 side = shape_.side * (gr::dot(to.thumb, shape_.side) < 0 ? -1.0f : 1.0f), ahead = to.ahead - side * gr::dot(to.ahead, side);
                to.at = lever_.held_at(), to.thumb = side, to.ahead = gr::length(ahead) > 0.2f ? gr::normalize(ahead) : shape_.out * -1.0f;
            }
            const bool swings = door_.holder() == h;
            if (swings) { // round its edge, upright
                const gr::Vec3 up = gr::Vec3{0, 1, 0} * (to.thumb.y < 0 ? -1.0f : 1.0f), ahead = to.ahead - up * gr::dot(to.ahead, up);
                to.at = door_.held_at(), to.thumb = up, to.ahead = gr::length(ahead) > 0.2f ? gr::normalize(ahead) : door_.turned(shape_.out * -1.0f);
            }
            const float grip = has || pulls || swings ? 1.0f : hand[h].grip, point = has || pulls || swings ? 1.0f : std::max(hand[h].trigger, hand[h].trigger > 0.05f ? grip : 0.0f);
            float wants[5] = {has ? 1.0f : 0.15f + 0.65f * std::max(grip, 0.5f * hand[h].trigger), 0.12f + 0.88f * point, 0.18f + 0.82f * grip, 0.22f + 0.78f * grip, 0.26f + 0.74f * grip};
            if (const float p = has ? 0 : std::max(screen_.points(h), button_.points(h)); p > 0) { // the first finger stretched out, the others closed
                constexpr float kPointing[5] = {0.7f, 0.0f, 0.85f, 0.9f, 0.9f};
                for (int f = 0; f < 5; f++) wants[f] += (kPointing[f] - wants[f]) * p;
            }
            if (const int t = things_.held(h); t >= 0) { // as far as it lets them
                const gr::Vec3& half = things_.all[size_t(t)].half;
                const float closed = std::clamp(1.05f - std::min({half.x, half.y, half.z}) * 2 / 0.11f, 0.3f, 0.95f);
                const Grip* const g = things_.grip(h);
                for (int f = 0; f < 5; f++) for (int k = 0; k < 3; k++) to.bent[f][k] += ((g ? g->bent[f][k] : closed * (f ? 1.0f : 0.8f)) - to.bent[f][k]) * quick;
                to.across += ((g ? g->across : 0) - to.across) * quick;
            } else {
                for (int f = 0; f < 5; f++) for (float& b : to.bent[f]) b += (wants[f] - b) * quick;
                to.across -= to.across * quick;
            }
        }
        return buzz;
    }

    const Lever& pull() const { return lever_; }
    const Swing& door() const { return door_; }
    // The button for a finger that is near.
    const TouchButton& button() const { return button_; }
    // The terminal's screen: a ray goes to that.
    const ScreenHands& screen() const { return screen_; }
    bool at_screen() const { return screen_.state() > 0 && terminal_.state; }        // its button and stick are the terminal's
    const gr::Vec3& touched_at() const { return touched_at_; }
    uint32_t touched() const { return touched_; }                                    // how many times a terminal that is off was
    const std::pair<int, int>& film() const { return shows_; }                        // what is on it; index below 0: nothing yet
    // How much of the cursor is seen where the screen has no picture of ours to draw it into (it is off, or only begins).
    float bare_cursor() const { return screen_.hand() < 0 || (terminal_.state == 2 && shows_.second >= 0) ? 0 : screen_.cursor(); }
    ScreenMarks marks() const {
        ScreenMarks m;
        if (shows_.second < 0 || terminal_.state != 2) return m;
        m.x = screen_.x(), m.y = screen_.y(), m.cursor = screen_.hand() < 0 ? 0 : screen_.cursor();
        if (screen_.lights() && terminal_.over == 1 && terminal_.box[0] > 250 && terminal_.page == 1) std::copy_n(terminal_.box, 4, m.box.begin()); // (folders and keys shine by themselves)
        return m;
    }

    // The terminal's screen nearest to the eyes, for them to be level with (FirstPerson::screen): its middle, and the way it faces.
    static bool faces_screen(const LevelRenderer& level, const gr::Vec3& eye, float at[3], float out[2]) {
        const LevelRenderer::Screen* best = nullptr;
        float nearest = 2.6f;
        for (const LevelRenderer::Screen& s : level.screens())
            if (const float away = gr::length(level.screen_at(s) - eye); away < nearest && level.screen_shown(s)) nearest = away, best = &s;
        if (!best) return false;
        std::vector<LevelRenderer::ScreenTriangle> all;
        level.screen_triangles(*best, all);
        gr::Vec3 faces{};
        for (const auto& t : all) { // (whichever way its corners go round: as its picture is seen the right way round)
            const gr::Vec3 a = t.at[1] - t.at[0], b = t.at[2] - t.at[0], n{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
            const float u = (t.uv[1][0] - t.uv[0][0]) * (t.uv[2][1] - t.uv[0][1]) - (t.uv[1][1] - t.uv[0][1]) * (t.uv[2][0] - t.uv[0][0]);
            faces = faces + n * (u < 0 ? -1.0f : 1.0f);
        }
        const float flat = std::hypot(faces.x, faces.z);
        if (!(flat > 0)) return false;
        const gr::Vec3 middle = level.screen_at(*best);
        at[0] = middle.x, at[1] = middle.y, at[2] = middle.z, out[0] = faces.x / flat, out[1] = faces.z / flat;
        return true;
    }

    // --orders "card": a hand of its own takes the card and puts it in, to try all of it with nobody there.
    void try_documents() { given_ = true, gives_ = 1; } // --orders "documents": as if they were in her hand (level 1's end, and on to the next)
    // The next time this level ("Production/HAB_Airport") begins, its opening scene is not seen. Empty: it is.
    void unseen(const std::string& level) { unseen_ = level; }
    bool skips() const { return skips_; }                         // its opening goes by, unseen;
    bool skips_film() const { return skips_ && film_shown_; }      // and a film of it is on, which the game ends when A is held
    void try_card() { acts_ = 0; }
    void try_lever() { pulls_ = true; } // --orders "lever": the one she is at is pulled; again, and the door it let go is thrown open
    void try_suit() { suited_ = true; } // as if she came in one

private:
    // The screen she is at: the running terminal's, or one that is off and near enough to touch. The hand (1, 2) whose finger has just touched it.
    int screen(LevelRenderer& level, float dt, const Hand (&hand)[2], const gr::Vec3& eye, bool free, float size) {
        off_ -= dt;
        const LevelRenderer::Screen* best = nullptr;
        const gr::Vec3 about = terminal_.state ? gr::Vec3{terminal_.at[0], terminal_.at[1], terminal_.at[2]} : eye;
        float nearest = terminal_.state ? 0.7f : 1.6f;
        shows_ = {0, -1};
        if (free) for (const LevelRenderer::Screen& s : level.screens()) {
            const float away = gr::length(level.screen_at(s) - about);
            if (away < nearest && level.screen_shown(s)) nearest = away, best = &s;
        }
        glass_.clear();
        if (best) {
            level.screen_triangles(*best, found_);
            for (const auto& t : found_) glass_.push_back({t.at, t.uv});
            if (terminal_.state) shows_ = level.screen_film(*best);
        }
        // (One that is off is pointed at just so, as long as it can be turned on: by the hand that the game's button goes by.)
        const bool dark = best && !terminal_.state && off_ > 0 && gr::length(level.screen_at(*best) - off_at_) < 1.2f, on = terminal_.state || dark;
        ScreenHands::Hand hands[2];
        for (int h = 0; h < 2; h++) {
            HandPose as;
            as.is = hand[h].is, as.at = hand[h].at.at, as.ahead = hand[h].at.y * -1.0f, as.thumb = hand[h].at.z * -1.0f, as.size = size;
            hands[h] = {hand[h].is, things_.held(h) < 0 && card_.holder() != h, hand[h].press, hand[h].from, hand[h].along, hand[h].at.at, !dark || h == 1};
            if (hand[h].is && level.hand_rig().ready() && best) hands[h].tip = level.hand_rig().tip(h, as, 1);
        }
        screen_.frame(dt, glass_, eye, on, hands);
        if (screen_.tapped() && !terminal_.state) touched_++, touched_at_ = screen_.end(), std::printf("moment: a terminal touched\n");
        return screen_.tapped() ? screen_.tapper() + 1 : 0;
    }
    // The lever nearest to her, if the game says that its locker can be used. (Its icon is at the locker's foot.) As she comes in a suit it lets go the door of the side
    // that has none, and she opens that; only then is the game told, which does all of it by itself. Else the lever alone does it.
    Buzz lever(LevelRenderer& level, float dt, const Hand (&hand)[2], const gr::Vec3& eye, bool free) {
        const LevelRenderer::Pull* best = nullptr;
        float nearest = 0.6f;
        for (const auto& l : level.levers())
            if (const float away = std::hypot(l.hinge.x - icon_.x, l.hinge.z - icon_.z); away < nearest && std::abs(l.hinge.y - icon_.y) < 2.2f && level.place_shown(l.places[0])) nearest = away, best = &l;
        if (door_.on() && !changes_ && gr::length(eye - shape_.hinge) > 3.5f) door_.clear(), lever_.clear(); // (she left it)
        if (door_.on()) best = nullptr;
        else if (best) {
            // Of its two halves the one on the side that is to be opened: where no suit hangs as she comes in one, else where one does.
            const bool wears = suited_ || !level.helmets(eye_).empty();
            const LevelRenderer::Door* opens = nullptr;
            lets_ = -1;
            for (const int d : best->doors) if (const auto& one = level.doors()[size_t(d)]; level.place_shown(one.places[0]) && level.has_suit(one) != wears) { opens = &one, lets_ = wears ? d : -1; break; }
            shape_.side = best->side, shape_.up = best->up, shape_.out = best->out;
            const float whole = Lever::Shape{}.half;
            const int half = opens ? (gr::dot((opens->hinge + opens->latch * 0.5f) - best->hinge, best->side) > 0 ? 1 : -1) : 0;
            float middle = 0;
            lever_places_.clear();
            for (size_t i = 0; i < best->places.size(); i++) if (!half || best->middles[i] * float(half) > 0) lever_places_.push_back(best->places[i]), middle = half ? best->middles[i] : 0;
            if (lever_places_.empty()) lever_places_ = best->places;
            shape_.half = middle != 0 ? whole / 2 : whole, shape_.hinge = best->hinge + best->side * middle;
        }
        else if (!lever_.moved()) { lever_.clear(), cue_.frame(dt, false, 1e9f); return {}; }
        Lever::Hand hands[2];
        for (int h = 0; h < 2; h++) hands[h] = {hand[h].is, things_.held(h) < 0 && things_.near(h) < 0 && card_.holder() != h, hand[h].at.at, hand[h].from, hand[h].along, hand[h].grip};
        const bool can = best && free && presses_, tried = std::exchange(pulls_, false);
        const auto told = [&](const gr::Vec3& at) { pulled_ = 3, touched_++, touched_at_ = at; };
        const bool pulled = lever_.frame(dt, can || door_.on(), shape_, hands) || (tried && can);
        if (pulled) {
            std::printf("moment: a lever pulled\n");
            if (lets_ < 0) told(icon_);
            else {
                const LevelRenderer::Door& d = level.doors()[size_t(lets_)];
                which_ = lets_, used_at_ = icon_, door_.begin({d.hinge, d.latch, d.up, d.way});
            }
        }
        Swing::Hand holds[2];
        for (int h = 0; h < 2; h++) holds[h] = {hands[h].is, hands[h].free && lever_.holder() != h, hands[h].at, hands[h].from, hands[h].along, hands[h].grip};
        if (door_.frame(dt, free && lever_.holder() < 0, holds) || (tried && door_.on() && !can && !door_.opened())) {
            if (!door_.opened()) door_.throw_open();
            told(used_at_), std::printf("moment: the locker's door opened\n");
        }
        // What is next of the two shines, wherever the hands are.
        const bool door = door_.waits(), bar = (can || (best && free && far_)) && !door_.on() && lever_.holder() < 0;
        float away = 1e9f;
        for (int h = 0; h < 2; h++) if (hands[h].is) away = std::min(away, door ? door_.away(hands[h].at) : gr::length(lever_.bar() - hands[h].at));
        for (int h = 0; h < 2; h++) if (door ? door_.takes(h) : lever_.takes(h)) away = 0;
        cue_.frame(dt, door || bar, away);
        if (const int shines = door ? 2 : bar ? 1 : 0; shines != std::exchange(shines_, shines)) std::printf("moment: %s, %.1f m off\n", shines == 2 ? "a door shines" : shines ? (shape_.half < Lever::Shape{}.half ? "half a lever shines" : "a lever shines") : "neither lever nor door shines", double(gr::length(eye - shape_.hinge)));
        level.cue_at[3] = 0;
        const bool lit = cue_.now() > 0;
        if (lever_.moved() || (lit && !door_.on())) for (const int place : lever_places_) {
            LevelRenderer::Elsewhere e;
            const float* r = level.place_rows(place);
            const float turn = lever_.angle() - shape_.rest, c = std::cos(turn), s = std::sin(turn);
            for (int k = 0; k < 4; k++) { // about the hinge, from upright outwards
                const gr::Vec3 v = gr::Vec3{r[k], r[4 + k], r[8 + k]} - (k == 3 ? shape_.hinge : gr::Vec3{});
                const float x = gr::dot(v, shape_.side), y = gr::dot(v, shape_.up), z = gr::dot(v, shape_.out);
                const gr::Vec3 to = shape_.side * x + shape_.up * (y * c - z * s) + shape_.out * (z * c + y * s) + (k == 3 ? shape_.hinge : gr::Vec3{});
                e.rows[k] = to.x, e.rows[4 + k] = to.y, e.rows[8 + k] = to.z;
            }
            e.place = place, e.cued = lit && !door_.on();
            level.elsewhere.push_back(e);
        }
        if (door_.on() && which_ >= 0 && size_t(which_) < level.doors().size()) {
            const LevelRenderer::Door& d = level.doors()[size_t(which_)];
            const gr::Vec3 at = door_.edge(); // (it has no handle: the middle of its free edge)
            level.cue_at[0] = at.x, level.cue_at[1] = at.y, level.cue_at[2] = at.z, level.cue_at[3] = 0.2f;
            for (const int place : d.places) {
                LevelRenderer::Elsewhere e;
                const float* r = level.place_rows(place);
                for (int k = 0; k < 4; k++) {
                    const gr::Vec3 v = gr::Vec3{r[k], r[4 + k], r[8 + k]} - (k == 3 ? d.hinge : gr::Vec3{}), to = door_.turned(v) + (k == 3 ? d.hinge : gr::Vec3{});
                    e.rows[k] = to.x, e.rows[4 + k] = to.y, e.rows[8 + k] = to.z;
                }
                e.place = place, e.cued = lit;
                level.elsewhere.push_back(e);
            }
        }
        // (What the game's own animation of it sounds like, piece by piece as the hand does it.)
        const char* const sound = pulled ? "play_lever_pull_02_small" : lever_.taken() ? "Play_ANIM_Lever_OneHand_Foley_HandGrab" : door_.moved() ? "Play_DOOR_Locker_Trongbox" : nullptr;
        const bool by_door = door_.ticks() >= 0;
        const float strength = by_door ? door_.strength() : lever_.strength();
        return {by_door ? door_.ticks() : lever_.ticks(), strength, strength > 0.9f ? 0.09f : 0.035f, sound};
    }
    // The button nearest to her: the game says which can be pressed, by its icon; the level has it.
    Buzz button(LevelRenderer& level, float dt, const Hand (&hand)[2], const gr::Vec3& eye, bool free, float size) {
        LevelRenderer::Button* best = nullptr;
        float nearest = 0.5f;
        for (auto& b : level.buttons()) {
            b.in = b.glow = 0;
            if (const float away = gr::length(b.at - icon_); away < nearest && level.place_shown(b.place)) nearest = away, best = &b;
        }
        if (!best) { button_.clear(); return {}; }
        TouchButton::Hand hands[2];
        for (int h = 0; h < 2; h++) {
            HandPose as;
            as.is = hand[h].is, as.at = hand[h].at.at, as.ahead = hand[h].at.y * -1.0f, as.thumb = hand[h].at.z * -1.0f, as.size = size;
            hands[h] = {hand[h].is, things_.held(h) < 0 && card_.holder() != h, hand[h].press, hand[h].at.at, hand[h].from, hand[h].along};
            if (hand[h].is && level.hand_rig().ready()) hands[h].tip = level.hand_rig().tip(h, as, 1);
        }
        faces_ = best->out;
        button_.frame(dt, free && presses_, best->at, best->out, best->radius, eye, hands);
        best->in = button_.in(), best->glow = button_.glow();
        if (button_.clicked() >= 0) { touched_++, touched_at_ = icon_; std::printf("moment: a button pressed\n"); return {button_.clicked(), 0.8f, 0.03f}; }
        if (button_.refused() >= 0) return {button_.refused(), 0.2f, 0.02f};
        return {};
    }
    void begin() {
        pickups_.clear(), picked_.fill(0), near_her_ = {}, at_belt_[0] = at_belt_[1] = false, lever_.clear(), door_.clear(), pulled_ = 0, changes_ = skips_ = fades_ = false, off_ = 0, button_.clear(), presses_ = false;
        veil_.begin(), given_ = false, gives_ = 0;
        blink_.reset(), lid_.reset(), used_.clear(), first_ = {};
        woke_ = lay_ = lies_ = dressing_ = dressed_ = keeps_ = stands_ = up_ = was_first_ = stays_ = scripted_ = back_ = was_own_ = here_ = false;
        screen_.clear();
        card_ = {}, slot_ = spent_ = -1, press_ = 0, things_.clear(), based_.clear();
        asks_.clear(), flare_ = swaps_ = swap_hand_ = lights_ = -1, lets_go_ = flare_near_ = false, landing_ = -1, stows_ = 0, burning_.clear(), forgets_ = true, was_fire_ = -1, bare_ = false;
    }
    // Loose things: where the hands have them, or where they fell. True for a hand (1, 2) that has just taken one.
    int things(LevelRenderer& level, float dt, const Hand (&hand)[2], const gr::Vec3& eye, const gr::Vec3& ahead, bool free, float size) {
        const auto& loose = level.loose();
        if (things_.all.size() > loose.size()) things_.clear(), based_.clear(), pickups_.clear(), burning_.clear(), dropped_.clear(), caps_.clear(), flare_ = swaps_ = landing_ = was_fire_ = -1;
        if (std::exchange(forgets_, false)) { for (const int i : dropped_) level.give_back(i); for (const int i : caps_) things_.forget(i), level.give_back(i); dropped_.clear(), caps_.clear(); } // (a save loaded: she has them, or not, as it says)
        pickups(level, dt, free);
        const int shown = carries_.is && flares_ ? level.held_flare() : -1;
        things_.all.resize(loose.size()), based_.resize(loose.size()); // (pickups are added to them as they are come upon)
        const auto stand = [](const float* r) { return Stand{{r[3], r[7], r[11]}, gr::normalize({r[0], r[4], r[8]}), gr::normalize({r[1], r[5], r[9]}), gr::normalize({r[2], r[6], r[10]})}; };
        for (size_t i = 0; i < loose.size(); i++) {
            Things::Thing& t = things_.all[i];
            if (t.out) continue;
            t.rest = stand(level.place_rows(loose[i].places[0])), t.rest.at = t.rest.point(loose[i].middle), t.half = loose[i].half;
            t.shown = std::any_of(loose[i].places.begin(), loose[i].places.end(), [&](int p) { return level.place_shown(p); });
            if (const auto it = pickups_.find(int(i)); it != pickups_.end()) t.shown = t.shown && it->second.listed && it->second.gone <= 0;
            if (int(i) == shown || int(i) == was_fire_ || (stows_ > 0 && int(i) == stowed_)) t.shown = false; // (it is given, not taken; or it is in her pockets by now)
            if (documents(loose[i], t)) t.shown = t.shown && !given_ && presses_ && gr::length(icon_ - kDocuments) < 0.5f, t.kept = true; // (as soon as the game would have them taken)
        }
        fit(level, eye, hand, size, shown);
        Things::Hand holds[2];
        for (int h = 0; h < 2; h++) holds[h] = {hand[h].is, free && !near_[h] && card_.holder() != h && !lever_.takes(h) && !door_.takes(h), hand[h].at, hand[h].grip, hand[h].from, hand[h].along, to_card_[h]};
        if (free) give(level, shown, holds, dt);
        const int had[2] = {things_.held(0), things_.held(1)};
        int took = things_.frame(dt, holds, eye, [&](const gr::Vec3& at, float radius, std::vector<Things::Triangle>& out) { level.solid_near(at, radius, out); });
        // The documents: in her hand for good. A second on, the game is told that they were used: it goes black by itself, and on to its film.
        for (int h = 0; h < 2 && !given_; h++) if (const int t = things_.held(h); t >= 0 && t != flare_ && things_.all[size_t(t)].kept) given_ = true, gives_ = 1, std::printf("moment: the documents taken\n");
        if (given_ && veil_.shade() <= 0 && (gives_ -= dt) <= 0) gives_ = 1, touched_++, touched_at_ = kDocuments, std::printf("moment: the documents used\n"); // (again, if it did not hear)
        at_chest_ = keep(had, hand, eye - gr::Vec3{0, kChest, 0} + ahead * 0.02f);
        flare(level, shown, hand, dt);
        for (size_t i = 0; i < loose.size(); i++) {
            const Things::Thing& t = things_.all[i];
            std::vector<Based>& based = based_[i];
            if (const auto it = pickups_.find(int(i)); it != pickups_.end() && it->second.gone > 0) { // (hers: the game puts it away a frame or two later)
                for (const int p : loose[i].places) hide(level, p);
                based.clear();
                continue;
            }
            if ((int(i) == shown || int(i) == was_fire_ || (stows_ > 0 && int(i) == stowed_)) && !t.out) { // (at a hand of the game's own)
                for (const int p : loose[i].places) hide(level, p);
                based.clear();
                continue;
            }
            if (!t.out) { based.clear(); if (!things_.shows(int(i))) continue; }
            if (t.out && based.empty()) {
                for (const int p : loose[i].places) { // (a level may have two of it in one place, one of them hidden)
                    based.push_back({level.place_shown(p), {}});
                    std::copy_n(level.place_rows(p), 12, based.back().rows.begin());
                }
                std::printf("thing: %s taken\n", loose[i].name.c_str() + loose[i].name.rfind('\\') + 1);
            }
            const Stand by = t.out ? t.now * t.rest.inverse() : Stand{};
            for (size_t k = 0; k < loose[i].places.size(); k++) {
                if (t.out ? !based[k].is : !level.place_shown(loose[i].places[k])) continue;
                if (bare_ && int(i) == flare_ && level.is_cap(loose[i].places[k])) { hide(level, loose[i].places[k]); continue; }
                LevelRenderer::Elsewhere e;
                const float* r = !t.out || loose[i].lively ? level.place_rows(loose[i].places[k]) : based[k].rows.data();
                for (int c = 0; c < 4; c++) {
                    const gr::Vec3 v{r[c], r[4 + c], r[8 + c]}, to = !t.out ? v : c < 3 ? by.way(v) : by.point(v);
                    e.rows[c] = to.x, e.rows[4 + c] = to.y, e.rows[8 + c] = to.z;
                }
                e.place = loose[i].places[k], e.glows = things_.shows(int(i)) || (t.hand >= 0 && at_belt_[t.hand]), e.keeps = keeps(int(i)), e.carried = t.hand == 1;
                level.elsewhere.push_back(e);
            }
        }
        return took;
    }

    static void hide(LevelRenderer& level, int place) {
        if (!level.place_shown(place)) return;
        LevelRenderer::Elsewhere e;
        e.place = place, std::copy_n(level.place_rows(place), 12, e.rows), e.rows[7] -= 1000;
        level.elsewhere.push_back(e);
    }

    // Flares. The game has the one in her hand, burns it down and counts the rest (LiveFrame::held); it is seen in the player's own hand, lit by that hand's
    // trigger, and flies as it is let go. One of the world's is taken like any pickup; lit, it is hers first, and then the same as any other.
    static Stand stand_of(const float* r) { return {{r[3], r[7], r[11]}, gr::normalize({r[0], r[4], r[8]}), gr::normalize({r[1], r[5], r[9]}), gr::normalize({r[2], r[6], r[10]})}; }
    void asks(uint32_t what, LiveAsk with = {}) { with.number = ++asked_, with.what = what, asks_.push_back(with); }
    // What goes into her pockets if it is let go of at her chest: what the game would have her take along, and flares that do not burn.
    bool keeps(int thing) const { return (thing == flare_ && !carries_.lit && landing_ < 0) || dropped_.contains(thing) || pickups_.contains(thing); }
    // The way a flare in the world lies, by one of ours: the game's own model of it lies along its z, and is turned and put by its burning end.
    static LiveAsk placed(const Stand& s, const gr::Vec3& end, const gr::Vec3& goes) { return {0, 0, {s.x.x, s.y.x, s.z.x, end.x, s.x.y, s.y.y, s.z.y, end.y, s.x.z, s.y.z, s.z.z, end.z}, {goes.x, goes.y, goes.z}, 0}; }
    static LevelRenderer::Move move(const Stand& from, const Stand& to, bool held, LevelRenderer::Move::Shows shows = LevelRenderer::Move::All) {
        const Stand by = to * from.inverse();
        return {from.at, {by.x.x, by.y.x, by.z.x, by.at.x, by.x.y, by.y.y, by.z.y, by.at.y, by.x.z, by.y.z, by.z.z, by.at.z}, held, shows};
    }
    // Where the game has a thing, by its box's middle.
    static Stand lies(const LevelRenderer& level, const LevelRenderer::Loose& l) { Stand s = stand_of(level.place_rows(l.places[0])); s.at = s.point(l.middle); return s; }
    // Those thrown. Each is ours from the hand to where it lies, and can be taken again and thrown again; the game's own burns under it, counted, heard and found by
    // whoever looks for one, and what it shows of light and smoke is seen at ours. So nothing jumps as one goes over to the other.
    void burning(LevelRenderer& level, float dt) {
        const auto& loose = level.loose();
        for (size_t i = 0; i < burning_.size();) {
            Burning& b = burning_[i];
            const auto& l = loose[size_t(b.thing)];
            Things::Thing& t = things_.all[size_t(b.thing)];
            b.gone = std::any_of(l.places.begin(), l.places.end(), [&](int p) { return level.place_shown(p); }) ? 0 : b.gone + dt;
            if (b.gone > 0.2f || !t.out) { things_.forget(b.thing), std::printf("moment: a thrown flare has burnt down\n"), burning_.erase(burning_.begin() + ptrdiff_t(i)); continue; }
            const Stand at = b.gone > 0 ? b.at : lies(level, l);
            const bool held = t.hand >= 0;
            if (gr::length(at.at - b.at.at) > 0.3f) b.was = b.at, b.jumped = 0.15f; // (put elsewhere: not all of what it shows is there at once)
            b.at = at, b.jumped -= dt;
            level.along.push_back(move(at, t.now, held));
            if (b.jumped > 0) level.along.push_back(move(b.was, t.now, held));
            t.shown = held || !carries_.lit; // (the game has one burning in her hand and no more)
            if (held && swaps_ < 0 && asks_.empty() && !lets_go_ && !(carries_.is && (carries_.lit || flare_ < 0))) { // taken again: the game has it in her hand from now on, for what is left of it, and not in the world
                if (carries_.is) part(level);
                LiveAsk with{};
                with.of = b.of, asks(ASK_TAKE, with), bare_ = true, swaps_ = b.thing, swap_hand_ = t.hand, swapping_ = 4;
                std::printf("moment: a burning flare taken again\n");
            }
            i++;
        }
    }
    // Its cap, as it is lit: off the burning end, and a thing like any other from then on. (The game has her other hand take it off, which is not seen here.) The last few lie about.
    void break_off(LevelRenderer& level) {
        const size_t from = size_t(flare_);
        const auto places = level.loose()[from].places;
        const auto cap = std::find_if(places.begin(), places.end(), [&](int p) { return level.is_cap(p); });
        if (cap == places.end()) { bare_ = true; return; }
        const size_t k = size_t(cap - places.begin());
        if (based_[from].size() <= k) return; // (not in the hand yet)
        bare_ = true;
        const int one = level.copy_of(flare_, true);
        if (one < 0) { std::printf("moment: its cap is off, and gone: no place for it\n"); return; }
        const auto& l = level.loose()[size_t(one)];
        things_.all.resize(level.loose().size()), based_.resize(level.loose().size()), based_[size_t(one)].clear();
        const Things::Thing& of = things_.all[from];
        Stand now = stand_of(based_[from][k].rows.data());
        now.at = now.point(l.middle);
        Things::Thing& to = things_.all[size_t(one)];
        to = {}, to.rest = lies(level, l), to.half = l.half, to.now = of.now * of.rest.inverse() * now, to.out = to.awake = to.shown = true;
        to.speed = of.speed + of.now.y * 1.1f + of.now.x * 0.5f, to.spin = of.now.z * 11.0f + of.now.x * 4.0f;
        caps_.push_back(one);
        if (caps_.size() > 3) things_.forget(caps_.front()), level.give_back(caps_.front()), caps_.pop_front();
        std::printf("moment: its cap is off\n");
    }
    // The unlit one that the game has in her hand goes on as a thing like any other, in the player's or let go of: the game no longer counts it, until it is hers again.
    bool part(LevelRenderer& level) {
        const int one = level.copy_of(flare_);
        if (one < 0) { things_.forget(flare_), asks(ASK_AWAY), lets_go_ = true, flare_ = -1; return false; } // (too many lie about: into her pockets)
        things_.all.resize(level.loose().size()), based_.resize(level.loose().size());
        Things::Thing& to = things_.all[size_t(one)];
        to = {}, to.rest = lies(level, level.loose()[size_t(one)]), to.half = level.loose()[size_t(one)].half, based_[size_t(one)].clear();
        things_.goes_on(flare_, one, things_.all[size_t(flare_)].now), dropped_.insert(one), asks(ASK_DROP), lets_go_ = true, flare_ = -1;
        return true;
    }
    // The one that has just been thrown, once the game has its own in the world.
    void land(LevelRenderer& level, float dt) {
        Things::Thing& t = things_.all[size_t(flare_)];
        level.along.push_back(move(leaves_, as_thrown(t.now), false)); // (its light may be there before it)
        std::vector<int> is = level.flares();
        std::erase_if(is, [&](int p) { return std::find(lay_there_.begin(), lay_there_.end(), p) != lay_there_.end(); });
        const int as = is.empty() ? -1 : level.one_of(is);
        if (as >= 0) {
            things_.all.resize(level.loose().size()), based_.resize(level.loose().size());
            Things::Thing& to = things_.all[size_t(as)];
            const auto& l = level.loose()[size_t(as)];
            pickups_.erase(as), based_[size_t(as)].clear();
            to.rest = lies(level, l), to.half = l.half, to.grips[0] = to.grips[1] = nullptr;
            const Stand now = as_thrown(things_.all[size_t(flare_)].now, to.rest);
            things_.goes_on(flare_, as, now);
            burning_.push_back({as, uint32_t(landing_), to.rest, leaves_, 0.15f});
            std::printf("moment: the flare thrown is the game's, too\n");
        } else if ((thrown_ += dt) < 1) return;
        else things_.forget(flare_);
        flare_ = landing_ = -1;
    }
    // As one that is held along its y lies as the one that is thrown, along its z; with the same hand of axes as `like`.
    static Stand as_thrown(const Stand& s) { return {s.at, s.x, gr::cross(s.y, s.x), s.y}; }
    static Stand as_thrown(const Stand& s, const Stand& like) { Stand r = as_thrown(s); if (gr::dot(gr::cross(like.x, like.y), like.z) * gr::dot(gr::cross(r.x, r.y), r.z) < 0) r.y = r.y * -1.0f; return r; }
    // What the game has just put into her hand comes to the player's: the one that lit it, the right one, or the one that is free.
    void give(LevelRenderer& level, int shown, const Things::Hand (&holds)[2], float dt) {
        waits_ = shown >= 0 && flare_ < 0 ? waits_ + dt : 0;
        if (shown < 0 || flare_ >= 0 || lets_go_) return;
        if (swaps_ >= 0) { // (from the thing it was)
            swap_hand_ = things_.all[size_t(swaps_)].hand >= 0 ? things_.all[size_t(swaps_)].hand : swap_hand_, things_.forget(swaps_);
            if (const auto it = pickups_.find(swaps_); it != pickups_.end()) it->second.gone = 1.5f;
            if (dropped_.erase(swaps_)) level.give_back(swaps_);
            if (std::erase_if(burning_, [&](const Burning& b) { return b.thing == swaps_; })) was_fire_ = swaps_;
            swaps_ = -1;
        }
        int h = -1;
        for (const int one : {swap_hand_, 1, 0}) if (h < 0 && one >= 0 && holds[one].is && things_.held(one) < 0 && card_.holder() != one && !lever_.takes(one) && !door_.takes(one)) h = one;
        if (h < 0 || (!things_.all[size_t(shown)].grips[h] && waits_ < 1)) return;
        things_.give(shown, h, holds[h], {0, 1, 0}), things_.all[size_t(shown)].kept = swap_hand_ < 0 && holds[h].grip < Things::kGrip; // (without a grip it stays, until there has been one)
        flare_ = shown, swap_hand_ = -1, thrown_ = 0;
        if (!carries_.lit && was_fire_ < 0) bare_ = false;
        const Grip* const g = things_.grip(h);
        const gr::Vec3& half = things_.all[size_t(shown)].half;
        std::printf("moment: a flare in the %s hand, %.0f x %.0f x %.0f mm, %s, %.2f\n", h ? "right" : "left", double(half.x * 2000), double(half.y * 2000), double(half.z * 2000), g ? g->way : "guess", g ? double(g->good) : 0.0);
    }
    void flare(LevelRenderer& level, int shown, const Hand (&hand)[2], float dt) {
        const auto& loose = level.loose();
        flare_near_ = false, level.along.clear();
        for (int h = 0; h < 2; h++) {
            const bool now = hand[h].is && hand[h].trigger > (trigger_[h] ? 0.35f : 0.55f), pressed = now && !trigger_[h];
            trigger_[h] = now;
            const int t = things_.held(h);
            if (t < 0) continue;
            for (const Burning& b : burning_) flare_near_ |= b.thing == t;
            if (t == flare_) {
                if (hand[h].grip > Things::kGrip) things_.all[size_t(t)].kept = false;
                if (pressed && !carries_.lit && asks_.empty()) asks(ASK_LIGHT), lights_ = h, std::printf("moment: a flare lit\n");
            } else if (dropped_.contains(t)) { // (hers again as it is lit)
                flare_near_ = true;
                if (pressed && !carries_.lit && swaps_ < 0 && asks_.empty() && (!carries_.is || flare_ >= 0)) {
                    if (carries_.is) part(level); // (the other hand's stays there)
                    swaps_ = t, swap_hand_ = h, swapping_ = 4, asks(ASK_GIVE), asks(ASK_LIGHT), lights_ = h, std::printf("moment: a flare lit, that had been let go of\n");
                }
            } else if (const auto it = pickups_.find(t); flares_ && it != pickups_.end() && loose[size_t(t)].name.ends_with("FLARE\\BASE_TP")) {
                flare_near_ = true;
                if (pressed && !carries_.lit && swaps_ < 0 && (!carries_.is || flare_ >= 0)) {
                    if (carries_.is) part(level);
                    touched_++, touched_at_ = it->second.at, swaps_ = t, swap_hand_ = h, swapping_ = 4, asks(ASK_LIGHT), lights_ = h;
                    std::printf("moment: a flare from the world lit\n");
                }
            }
        }
        if (swaps_ >= 0 && (swapping_ -= dt) < 0) { // (the game did not take it; or has it in her pockets now)
            if (dropped_.erase(swaps_)) things_.forget(swaps_), level.give_back(swaps_);
            swaps_ = swap_hand_ = -1;
        }
        if (stows_ > 0) { // (one put away: gone once the game has counted it, or there again if it would not have it)
            if (carries_.count > counted_) dropped_.erase(stowed_), level.give_back(stowed_), stows_ = 0;
            else if ((stows_ -= dt) <= 0) std::printf("moment: she can carry no more flares\n");
        }
        if (lets_go_ && !carries_.is) lets_go_ = false;
        burning(level, dt);
        if (was_fire_ >= 0) { // (taken up burning: the game strikes the one in her hand from the start, so for as long the fire of the one it was is seen there)
            const auto& l = loose[size_t(was_fire_)];
            if (std::none_of(l.places.begin(), l.places.end(), [&](int p) { return level.place_shown(p); })) was_fire_ = -1;
            else if (flare_ >= 0) { const Stand at = lies(level, l); level.along.push_back(move(at, as_thrown(things_.all[size_t(flare_)].now, at), things_.all[size_t(flare_)].hand >= 0, carries_.lit ? LevelRenderer::Move::Goes : LevelRenderer::Move::All)); }
        }
        if (carries_.lit && flare_ >= 0 && landing_ < 0 && !bare_) break_off(level);
        if (flare_ >= 0 && landing_ >= 0) { land(level, dt); if (landing_ < 0) return; }
        if (flare_ < 0) return;
        Things::Thing& t = things_.all[size_t(flare_)];
        if (t.hand < 0 && !lets_go_ && carries_.is) {
            lets_go_ = true;
            if (carries_.lit) {
                const Stand by = t.now * t.rest.inverse();
                gr::Vec3 end = t.now.at;
                float most = -1e9f;
                for (const Based& b : based_[size_t(flare_)]) if (const gr::Vec3 at = by.point({b.rows[3], b.rows[7], b.rows[11]}); gr::dot(at, t.now.y) > most) most = gr::dot(at, t.now.y), end = at;
                leaves_ = as_thrown(t.now), lay_there_ = level.flares(), thrown_ = 0;
                asks(ASK_THROW, placed(leaves_, end, t.speed)), landing_ = int(asked_);
                std::printf("moment: a flare thrown, %.1f m/s\n", double(gr::length(t.speed)));
            } else {
                // Not lit it is hers only if it was brought to her chest. Else it is a thing like any other.
                const float fast = gr::length(t.speed);
                if (stowing_) things_.forget(flare_), flare_ = -1, asks(ASK_AWAY), std::printf("moment: a flare back in her pockets\n");
                else if (part(level)) std::printf("moment: a flare let go of unlit, %.1f m/s\n", double(fast));
                return;
            }
        }
        if (landing_ < 0 && !carries_.is && (thrown_ += dt) > 0.05f) { things_.forget(flare_), flare_ = -1; return; } // (it has burnt down)
        if (shown < 0) return;
        level.along.push_back(move(lies(level, loose[size_t(shown)]), things_.all[size_t(flare_)].now, things_.all[size_t(flare_)].hand >= 0, carries_.begins > 0 ? LevelRenderer::Move::Begins : LevelRenderer::Move::All));
        if (shown != flare_) for (const int p : loose[size_t(shown)].places) hide(level, p);
    }
    // For --orders "flare": held before her, lit, swung, let go.
    void act_flare(Hand (&hand)[2], float dt, const gr::Vec3& eye, const gr::Vec3& ahead) {
        flare_acts_ += dt;
        const float t = flare_acts_, swing = flare_drops_ ? 0.0f : std::clamp((t - flare_until_) / 0.25f, 0.0f, 1.2f);
        Stand at;
        at.at = eye - gr::Vec3{0, 0.25f, 0} + ahead * (0.35f + 0.5f * swing) + gr::Vec3{0, 0.15f * swing, 0};
        at.y = ahead * -1.0f, at.z = {0, -1, 0}, at.x = gr::cross(at.z, at.y); // (as a controller is, seen in the game's world)
        if (flare_tilts_ > 0) { // (turned over to its side, so many degrees, once it burns)
            const float turn = flare_tilts_ * 0.0174533f * std::clamp((t - 5.5f) / 0.4f, 0.0f, 1.0f);
            const gr::Vec3 side = gr::cross({0, 1, 0}, ahead);
            at.z = gr::Vec3{0, -1, 0} * std::cos(turn) + side * std::sin(turn), at.x = gr::cross(at.z, at.y);
        }
        hand[1] = {true, at, flare_lights_ && t > 1.5f && t < 1.8f ? 1.0f : 0.0f, t > 0.5f && t < flare_until_ + 0.2f ? 1.0f : 0.0f, at.at, ahead};
        if (flare_back_) { // (from before her to her chest)
            const float in = std::clamp((t - flare_until_ + 0.8f) / 0.5f, 0.0f, 1.0f);
            hand[1].at.at = hand[1].from = eye - gr::Vec3{0, 0.25f + 0.15f * in, 0} + ahead * (0.35f - 0.2f * in);
        }
        if (flare_takes_) {
            float nearest = 20;
            if (t < 0.5f) for (size_t i = 0; i < things_.all.size(); i++) if (dropped_.contains(int(i)) || std::any_of(burning_.begin(), burning_.end(), [&](const Burning& b) { return b.thing == int(i); }))
                if (const float d = gr::length(things_.all[i].at().at - eye); d < nearest) nearest = d, flare_from_ = things_.all[i].at().at;
            const float up = std::clamp((t - 0.7f) / 0.5f, 0.0f, 1.0f);
            hand[1].at.at = hand[1].from = flare_from_ + (hand[1].at.at - flare_from_) * up;
        }
        if (t > flare_until_ + 1.5f) flare_acts_ = -1;
    }

    // What of the level the game would have her take along: things like the others for a hand.
    void pickups(LevelRenderer& level, float dt, bool free) {
        picked_.fill(0);
        for (auto& [thing, p] : pickups_) p.listed = false, p.gone = std::max(p.gone - dt, 0.0f);
        looks_ += dt;
        const bool anew = looks_ > 0.25f; // (what is not found is looked for four times a second)
        for (size_t k = 0; free && k < near_her_.size() && near_her_[k].number; k++) {
            const gr::Vec3 at{near_her_[k].at[0], near_her_[k].at[1], near_her_[k].at[2]};
            auto it = std::find_if(pickups_.begin(), pickups_.end(), [&](const auto& p) { return p.second.number == near_her_[k].number && gr::length(p.second.at - at) < 0.05f; });
            if (it == pickups_.end()) {
                if (!anew) continue;
                looks_ = 0;
                const int thing = level.pickup_at(at);
                if (thing < 0) continue; // (nothing to be seen there: the game's own button does it)
                if (pickups_.contains(thing)) continue; // (two lie in one place: one after the other)
                std::printf("thing: a pickup, %s\n", level.loose()[size_t(thing)].name.c_str());
                it = pickups_.emplace(thing, Pickup{near_her_[k].number, at}).first;
            }
            it->second.listed = true, picked_[k] = near_her_[k].number;
        }
    }
    // A pickup let go of at her chest is hers. The hand feels it come there. The hands that have just felt something (1, 2).
    int keep(const int (&had)[2], const Hand (&hand)[2], const gr::Vec3& chest) {
        int felt = 0;
        stowing_ = false;
        for (int h = 0; h < 2; h++) {
            const auto it = pickups_.find(had[h]);
            const bool there = had[h] >= 0 && keeps(had[h]) && had[h] != swaps_ && hand[h].is && gr::length(hand[h].at.at - chest) < (at_belt_[h] ? kNear + 0.03f : kNear);
            const bool was = std::exchange(at_belt_[h], false);
            if (!there) continue;
            if (things_.held(h) == had[h]) { at_belt_[h] = true, felt |= int(!was) << h; continue; }
            if (things_.held(h ^ 1) == had[h]) continue; // (into the other hand)
            if (had[h] == flare_) { stowing_ = true, felt |= 1 << h; continue; } // (flare() does it)
            if (dropped_.contains(had[h])) {
                if (stows_ > 0) continue; // (one after the other)
                stowed_ = had[h], stows_ = 1.5f, counted_ = carries_.count, asks(ASK_GIVE), things_.forget(had[h]), felt |= 1 << h;
                std::printf("moment: a flare back in her pockets\n");
                continue;
            }
            Things::Thing& t = things_.all[size_t(had[h])];
            t.out = t.awake = false, t.speed = t.spin = {};
            it->second.gone = 1.5f; // (if the game does not take it, it is where it was again)
            touched_++, touched_at_ = it->second.at, felt |= 1 << h;
            std::printf("moment: a pickup kept\n");
        }
        return felt;
    }

    // What she has come for at the end of the first level: the folders where she sits down with them.
    bool documents(const LevelRenderer::Loose& l, const Things::Thing& t) const { return l.name.ends_with("GENERIC\\FILES") && gr::length(t.rest.at - kDocuments) < 0.45f && level_.starts_with("Production/BSP_Torrens"); }

    // How each thing near by would be held, worked out beside the game, one after another, the nearest to a hand first.
    void fit(const LevelRenderer& level, const gr::Vec3& eye, const Hand (&hand)[2], float size, int given) {
        const auto& loose = level.loose();
        if (fits_.valid()) {
            if (fits_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            Fitted done = fits_.get();
            if (done.size == size_) {
            std::printf("thing: %s, %zu and %zu ways to hold it, the best %.2f and %.2f, %.0f ms\n", done.name.c_str(), done.grips[0].size(), done.grips[1].size(), done.grips[0].empty() ? 0.0 : double(done.grips[0][0].good),
                        done.grips[1].empty() ? 0.0 : double(done.grips[1][0].good), done.ms);
            grips_[done.name] = std::move(done);
            }
        }
        if (!level.hand_rig().ready()) return;
        if (size != size_ && things_.held(0) < 0 && things_.held(1) < 0) { // (what is held is held by one of them)
            for (Things::Thing& t : things_.all) t.grips[0] = t.grips[1] = nullptr;
            grips_.clear(), size_ = size;
        }
        int next = -1;
        float nearest = 4;
        for (size_t i = 0; i < loose.size(); i++) {
            Things::Thing& t = things_.all[i];
            if (t.grips[0] || (!t.shown && int(i) != given)) continue;
            float away = 1 + gr::length(t.at().at - eye);
            for (const Hand& h : hand) if (h.is) away = std::min(away, gr::length(t.at().at - h.at.at));
            if (int(i) == given) away = 0;
            if (away > nearest) continue;
            if (const auto it = grips_.find(loose[i].name); it != grips_.end()) { for (int h = 0; h < 2; h++) t.grips[h] = &it->second.grips[h]; continue; }
            nearest = away, next = int(i);
        }
        if (next < 0) return;
        const Uint64 from = SDL_GetTicksNS();
        fits_ = std::async(std::launch::async, [rig = level.hand_rig(), name = loose[size_t(next)].name, solid = level.loose_solid(loose[size_t(next)]), half = loose[size_t(next)].half, size = size_, rest = things_.all[size_t(next)].rest] {
            SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
            const Uint64 began = SDL_GetTicksNS();
            Fitted f;
            f.name = name, f.size = size;
            for (int h = 0; h < 2; h++) f.grips[h] = Grips::find(rig, h, solid, half, gr::dot(gr::cross(rest.x, rest.y), rest.z) < 0, name, size);
            f.ms = double(SDL_GetTicksNS() - began) / 1e6;
            return f;
        });
        if (const double ms = double(SDL_GetTicksNS() - from) / 1e6; ms > 0.5) std::printf("thing: %s, %.2f ms to begin\n", loose[size_t(next)].name.c_str(), ms);
    }

    void act(Hand (&hand)[2], float dt) {
        if (card_.state() == CardReader::Away) { if (!stays_ && acts_ > 0) acts_ = -1; return; }
        acts_ += dt;
        auto ease = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
        Stand card = card_.place().toward(card_.on_line(-0.03f), ease((acts_ - 1) / 0.8f));
        if (acts_ > 1.8f) card = card_.on_line(-0.03f + 0.2f * ease((acts_ - 1.8f) / 1.5f));
        Stand at;
        at.y = card.y * -1.0f, at.z = card.z * -1.0f, at.x = gr::cross(at.y, at.z) * -1.0f, at.at = card.point({0, CardReader::kBar, CardReader::kBarAcross});
        hand[1] = {true, at, 0, acts_ > 0.6f && acts_ < 3.8f ? 1.0f : 0.0f};
        if (acts_ > 4.5f) acts_ = -1;
    }

    static constexpr uint32_t kLocker[2] = {15688, 15697}; // and the door of the locker she dresses from, its two halves
    static constexpr gr::Vec3 kDocuments{-31.433f, 8.884f, -0.861f}; // where the game's icon for them is
    static constexpr uint32_t kPodGlass = 9551; // the first level's: the glass of the pod she wakes in, of its reds.bin
    Blink blink_;
    Veil veil_;
    bool given_ = false; // the documents are in her hand;
    float gives_ = 0;    // seconds until the game is told
    Moved lid_;
    LiveFrame first_{};
    static constexpr float kChest = 0.38f, kNear = 0.16f; // metres under the eyes; from there, where what goes into her pockets is let go of
    struct Pickup { uint32_t number; gr::Vec3 at; bool listed = false; float gone = 0; }; // the game's number of it and 1, its icon's place; the game would have it taken now; seconds more that it is not seen
    std::map<int, Pickup> pickups_; // by which of the loose things
    std::array<LivePickup, LIVE_PICKUPS> near_her_{};
    std::array<uint32_t, LIVE_PICKUPS> picked_{};
    bool at_belt_[2] = {};
    int at_chest_ = 0; // the hands (1, 2) that have just come there with it, or let go of it there
    // One thrown: the thing it is; the number the game threw it by; where that has its own, and had it before it was put elsewhere, for how long that still counts; since when it is not seen any more.
    struct Burning { int thing; uint32_t of; Stand at, was; float jumped = 0, gone = 0; };
    std::vector<Burning> burning_;
    int was_fire_ = -1;          // the one it was, of one that was taken up burning, for as long as the game has both
    bool bare_ = false;          // the cap is off the one in her hand
    std::deque<int> caps_;       // caps that lie about
    std::set<int> dropped_;      // flares let go of unlit: the game knows nothing of them
    std::vector<int> lay_there_; // the flares the game had in the world as this one was thrown,
    Stand leaves_;               // from here;
    int landing_ = -1;           // the number that was asked by, until the game has it there
    int stowed_ = -1;            // one of dropped_ that has just been put away,
    float stows_ = 0;            // seconds for the game to count it, of
    uint32_t counted_ = 0;       // so many before
    bool stowing_ = false, forgets_ = false; // the one in her hand was let go of at her chest; dropped_ is to be done with
    LiveHeld carries_{};         // as the game last said
    std::deque<LiveAsk> asks_;   // of the game, the next one first
    uint32_t asked_ = 0;
    int flare_ = -1;             // which of things_ it is, while a hand has it or it flies
    bool lets_go_ = false, flare_near_ = false, trigger_[2] = {}; // let go of, and the game does not know yet; a hand has one of the world's; how each trigger was
    int swaps_ = -1, swap_hand_ = -1, lights_ = -1; // one of the world's that has been lit, and by which hand; the hand that has just lit one
    float swapping_ = 0, waits_ = 0, thrown_ = 0, flare_acts_ = -1, flare_until_ = 0, flare_tilts_ = 0;
    bool flare_lights_ = true, flare_back_ = false, flare_takes_ = false, flare_drops_ = false, flares_ = true;
    gr::Vec3 flare_from_;
    float looks_ = 1;
    TouchButton button_;
    Lever lever_;
    Swing door_; // of the suit locker, once its lever is down;
    int which_ = -1; // that of LevelRenderer::doors()
    gr::Vec3 used_at_, eye_; // the icon the lever is used by; the game's eye
    Cue cue_;
    bool suited_ = false;
    Lever::Shape shape_;
    int lets_ = -1; // the door that it lets go
    std::vector<int> lever_places_;
    bool pulls_ = false;     // try_lever
    float pulled_ = 0;       // seconds more in which the game may take what a lever does
    bool changes_ = false;   // into a suit, or out of it;
    bool skips_ = false, film_shown_ = false; // through a level's opening scene;
    float steady_ = 0;       // since when she is herself in it
    std::string unseen_;
    bool stands_there_ = false, fades_ = false; // she has come to stand again; and the rest of the game's own way out of the black is not seen
    bool presses_ = false;   // the game's button there can be pressed
    gr::Vec3 icon_{1e9f, 0, 0}, faces_;
    ScreenHands screen_;
    std::vector<ScreenHands::Triangle> glass_;
    std::vector<LevelRenderer::ScreenTriangle> found_;
    std::pair<int, int> shows_{0, -1};
    LiveTerminal terminal_{};
    uint32_t touched_ = 0;
    gr::Vec3 touched_at_;
    uint32_t loads_ = 0;
    bool up_ = false; // she has been herself since
    std::string level_;
    bool moving_ = false;
    bool lay_ = false, lies_ = false; // on the second level's floor: that has begun; and goes on, until the eyes open again
    bool woke_ = false, dressing_ = false, dressed_ = false, keeps_ = false, stands_ = false, was_first_ = false, here_ = false; // keeps_: her own eyes, whatever the game shows
    float rise_ = 0, rises_ = 0.8f, film_ = 0, interface_ = 1; // seconds of the way out of the dark, and how many it takes
    int turned_ = 0;
    float opens_ = 0; // seconds the locker has been at it
    Glow glow_;
    // A hand with nothing in it points at the card, from the slot's side of the wall, and at no loose thing straighter.
    bool points_at_card(const gr::Vec3& from, const gr::Vec3& along, const gr::Vec3& eye, int h) const {
        if (things_.held(h) >= 0 || things_.touches(h) || !card_.faces(eye)) return false;
        const auto straight = [&](const gr::Vec3& at) { const gr::Vec3 to = at - from; return gr::dot(to, along) / std::max(gr::length(to), 1e-4f); };
        const float card = straight(card_.card().at);
        const int t = things_.points(h);
        return card > 0.95f && (t < 0 || straight(things_.all[size_t(t)].at().at) <= card); // (18 degrees)
    }
    bool aimed_ = false, to_card_[2] = {}; // a hand points at the card, or is at it; each hand: from afar
    CardThing takes_;
    CardReader card_;
    Things things_;
    struct Fitted { std::string name; std::vector<Grip> grips[2]; double ms = 0; float size = 1; };
    float size_ = 1; // the hands' that `grips_` are for
    std::map<std::string, Fitted> grips_; // by its name: how it is held
    std::future<Fitted> fits_;
    struct Based { bool is; std::array<float, 12> rows; };
    std::vector<std::vector<Based>> based_; // where the level had those that are out, a row for each of their placements
    int slot_ = -1, spent_ = -1;
    std::set<int> used_;
    bool slots_phone_ = false, stays_ = false, scripted_ = false, back_ = false, was_own_ = false, near_[2] = {};
    static constexpr float kPress = 0.25f; // seconds; a little after the card is in, as the game has to have heard that this is what is used
    float press_ = 0, acts_ = -1;
    int shines_ = 0;                      // what has to be found, now: a lever, a door
    bool far_ = false;                    // what icon_ is at can be used once she is nearer
    float off_ = 0;                       // a terminal that is off can be turned on: for so long yet, unless it is said again;
    gr::Vec3 off_at_{};                   // its icon
};

} // namespace iso
