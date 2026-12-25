#pragma once

// What the player does with her own hands where the game has a button and an animation, and the scenes told with a blink:
// docs/VR_MOMENTS.md. Between the headset's loop (viewer.cpp) and what it draws.

#include "render/level_renderer.h"
#include "viewer/blink.h"
#include "viewer/card.h"
#include "viewer/first_person.h"

#include <cmath>
#include <cstdio>
#include <cstring>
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
        if (level != level_) level_ = level, blink_.reset(), lid_.reset(), used_.clear(), first_ = {}, woke_ = false;
        // Waking in the first level: she lies looking up through the glass of her pod, it opens, and she climbs out.
        if (!own && comfort.blink && !woke_ && blink_.state() == Blink::Open && level.starts_with("Production/BSP_Torrens") && std::hypot(frame.eye[0] - 2.69f, frame.eye[1] - 8.02f, frame.eye[2] - 12.53f) < 0.03f) { // (come to rest there)
            woke_ = true, blink_.hold(), lid_.reset(), first_ = frame, moving_ = false, turned_ = 0;
            std::printf("moment: the pod, its first look kept\n");
        }
        if (!blink_.holds()) return;
        for (uint32_t i = 0; i < frame.changed; i++) moving_ |= lists.changed[i].first == kPodGlass && blink_.state() == Blink::Held;
        // (however it goes: once she has sat up, or turned well away, there is nothing more to wait for)
        if (std::hypot(frame.eye[0] - first_.eye[0], frame.eye[1] - first_.eye[1], frame.eye[2] - first_.eye[2]) > 0.25f) turned_ = 1;
        std::memcpy(frame.view, first_.view, sizeof frame.view);
        std::memcpy(frame.eye, first_.eye, sizeof frame.eye);
        frame.field = first_.field;
    }

    // Once a frame; `own`: the game shows what her own eyes see. True: what is seen has changed at once.
    bool frame(float dt, bool own) {
        if (blink_.state() == Blink::Held) {
            lid_.frame(dt, moving_), moving_ = false;
            if (lid_.done() || turned_) blink_.close(), std::printf("moment: the pod is open; eyes shut\n");
        }
        const Blink::State before = blink_.state();
        const bool cut = blink_.frame(dt, own);
        if (before == Blink::Dark && blink_.state() == Blink::Opening) std::printf("moment: eyes open\n");
        // The card is in: the game's own go at it, seen with her own eyes, until it gives them back.
        if (card_.state() == CardReader::In) {
            if (!own) scripted_ = true;
            if (own && (scripted_ || card_.since() > 2.5f)) {
                std::printf("moment: the card, %s after %.1f s\n", scripted_ ? "done with" : "not taken", double(card_.since()));
                if (!slots_phone_) used_.insert(slot_);
                back_ = scripted_, card_.done(), stays_ = scripted_ = false;
            } else if (card_.since() > 20) card_.done(), stays_ = scripted_ = false;
        }
        else if (was_own_ && !own && slot_ >= 0 && !slots_phone_) used_.insert(slot_); // (done with the button)
        was_own_ = own;
        press_ -= dt;
        return cut;
    }

    // The player's own eyes are kept though the game looks from elsewhere.
    bool stays() const { return stays_; }
    // True once, as they are done with: she is to come to where they are.
    bool came_back() { return std::exchange(back_, false); }
    float light() const { return blink_.light(); }
    float clock() const { return blink_.clock(); }
    bool dark() const { return blink_.state() == Blink::Dark; }
    bool holds() const { return blink_.holds(); }
    // The game's button, pressed for her; and those it is not to hear of, as a hand is busy with something of ours.
    bool presses() const { return press_ > 0; }
    bool busy(int hand) const { return card_.holder() == hand || (card_.state() == CardReader::Ready && near_[hand]); }

    struct Hand { bool is = false; Stand at; float trigger = 0, grip = 0; }; // OpenXR's grip, in the game's world
    struct Buzz { int hand = -1; float strength = 0, seconds = 0; };
    // Her hands and what they do, before the level is drawn. `free`: she is in control. The strongest buzz to be felt.
    Buzz hands(LevelRenderer& level, float dt, const Hand (&given)[2], const gr::Vec3& eye, bool free, bool shown, const Comfort& comfort) {
        Hand hand[2] = {given[0], given[1]};
        level.elsewhere.clear();
        Buzz buzz;
        const auto& slots = level.card_slots();
        if (card_.state() == CardReader::Away || card_.state() == CardReader::Ready) { // the nearest slot
            int best = -1;
            float nearest = 1.25f;
            for (size_t i = 0; i < slots.size(); i++) {
                if (std::abs(slots[i].at.y - eye.y) > 1.2f || used_.contains(int(i))) continue;
                // (a console is known to take the card only in the first level: hers, by the pod she wakes in)
                if (!slots[i].phone && !level_.starts_with("Production/BSP_Torrens")) continue;
                if (const float away = std::hypot(slots[i].at.x - eye.x, slots[i].at.z - eye.z); away < nearest) nearest = away, best = int(i);
            }
            if (best >= 0 && best != slot_) std::printf("moment: a slot for the card at %.2f %.2f %.2f\n", double(slots[size_t(best)].at.x), double(slots[size_t(best)].at.y), double(slots[size_t(best)].at.z));
            slot_ = best;
        }
        const bool near = comfort.cards && slot_ >= 0 && size_t(slot_) < slots.size() && (free || stays_);
        if (near) {
            const auto& s = slots[size_t(slot_)];
            slots_phone_ = s.phone;
            card_.slot({s.at, s.up, s.left, s.into});
        }
        if (acts_ >= 0) act(hand, dt);
        CardReader::Hand holds[2];
        for (int h = 0; h < 2; h++) {
            holds[h] = {hand[h].is, hand[h].at, hand[h].grip};
            near_[h] = hand[h].is && card_.state() == CardReader::Ready && gr::length(hand[h].at.at - card_.card().at) < 0.16f;
        }
        const CardReader::Said said = card_.frame(dt, near, holds);
        if (said.buzz > 0) buzz = {said.hand, 0.08f + 0.22f * said.buzz, 0.03f};
        if (said.click) buzz = {said.hand < 0 ? card_.holder() : said.hand, said.in ? 0.8f : 0.4f, said.in ? 0.06f : 0.025f};
        if (said.in) press_ = 0.25f, stays_ = true, scripted_ = false, std::printf("moment: the card is in\n");
        if (slot_ >= 0 && size_t(slot_) < slots.size() && (comfort.cards || card_.state() != CardReader::Away)) {
            const Stand c = card_.card();
            const float rows[12] = {c.x.x, c.y.x, c.z.x, c.at.x, c.x.y, c.y.y, c.z.y, c.at.y, c.x.z, c.y.z, c.z.z, c.at.z};
            if (card_.shown() > 0) for (const int place : slots[size_t(slot_)].cards) {
                LevelRenderer::Elsewhere e;
                e.place = place, e.opacity = card_.shown();
                std::copy_n(rows, 12, e.rows);
                level.elsewhere.push_back(e);
            }
        }
        const float quick = 1 - std::exp(-dt / 0.04f);
        for (int h = 0; h < 2; h++) {
            const bool has = card_.holder() == h;
            const Stand at = has ? card_.holding() : hand[h].at;
            HandPose& to = level.hands[h];
            to.is = shown && comfort.hands && hand[h].is;
            to.at = at.at, to.ahead = at.y * -1.0f, to.thumb = at.z * -1.0f;
            const float grip = has ? 1.0f : hand[h].grip, point = has ? 1.0f : std::max(hand[h].trigger, hand[h].trigger > 0.05f ? grip : 0.0f);
            const float wants[5] = {has ? 1.0f : 0.15f + 0.65f * std::max(grip, 0.5f * hand[h].trigger), 0.12f + 0.88f * point, 0.18f + 0.82f * grip, 0.22f + 0.78f * grip, 0.26f + 0.74f * grip};
            for (int f = 0; f < 5; f++) to.bent[f] += (wants[f] - to.bent[f]) * quick;
        }
        return buzz;
    }

    // --orders "card": a hand of its own takes the card and puts it in, to try all of it with nobody there.
    void try_card() { acts_ = 0; }

private:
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

    static constexpr uint32_t kPodGlass = 9551; // the first level's: the glass of the pod she wakes in, of its reds.bin
    Blink blink_;
    Moved lid_;
    LiveFrame first_{};
    std::string level_;
    bool moving_ = false;
    bool woke_ = false;
    int turned_ = 0;
    CardReader card_;
    int slot_ = -1;
    std::set<int> used_;
    bool slots_phone_ = false, stays_ = false, scripted_ = false, back_ = false, was_own_ = false, near_[2] = {};
    float press_ = 0, acts_ = -1;
};

} // namespace iso
