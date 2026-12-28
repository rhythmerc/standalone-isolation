#pragma once

// What a lever or a door that a hand moves sounds like: recordings, played by how it moves (docs/VR_MOMENTS.md, "Levers"). While it moves one of its creaks runs, louder and a little
// quicker the faster it goes; as it stops, so does the creak, and the next move takes another. Or a short recording goes on for as long as it moves, by grains: small pieces of
// it from anywhere in it, each fading over into the next. A knock for what comes to its stop, and a small one for the hand that takes it.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>

namespace iso {

class Creak {
public:
    struct Clip { const int16_t* at = nullptr; int count = 0; float rate = 24000; }; // one channel
    struct Clips { const Clip* is = nullptr; int count = 0; };
    // moves, stops, taps: its recordings; slow, fast: how quick they run at the least speed and at the most; loud, stop, tap: how loud each is.
    struct Kind { Clips moves, stops, taps; float slow = 0.85f, fast = 1.2f, loud = 0.5f, stop = 0.8f, tap = 0.4f, grain = 0, low = 1, least = 0.25f; }; // least: how hard it strikes its stop at the least, 0..1; grain: seconds of one, 0: played through; low: all of it so much slower, and lower
    static constexpr float kStill = 0.06f, kFull = 5; // radians a second: no more than that is no movement; as loud as it gets
    static constexpr float kJump = 0.5f; // radians in one frame: it was put there, and did not go
    static constexpr float kOver = 0.04f; // seconds in which one creak goes over into the next

    explicit Creak(const Kind& kind) : kind_(kind) {}
    float least() const { return kind_.least; }
    uint32_t struck() const { return struck_.load(std::memory_order_relaxed); } // how often, so far

    // From the frame: where it stands now (radians) and how fast it goes; which side it is on (-1 left, 1 right).
    void moves(float angle, float dt, float side) {
        const float before = said_.exchange(angle, std::memory_order_relaxed);
        const float speed = dt > 0 && before > -10 && std::abs(angle - before) < kJump ? std::min(std::abs(angle - before) / dt, 12.0f) : 0;
        speed_.store(speed, std::memory_order_relaxed), side_.store(std::clamp(side, -1.0f, 1.0f), std::memory_order_relaxed);
    }
    void still() { said_.store(-100, std::memory_order_relaxed), speed_.store(0, std::memory_order_relaxed); }
    // It struck something, 0..1 hard: its stop; or a hand took it (light).
    void strikes(float hard, bool light = false) { hard_.store(hard, std::memory_order_relaxed), light_.store(light, std::memory_order_relaxed), struck_.fetch_add(1, std::memory_order_release); }

    // On the thread of sound: added to `out`, two channels.
    void add(float* out, int frames, float rate) {
        const float want = std::max(speed_.load(std::memory_order_relaxed) - kStill, 0.0f), side = side_.load(std::memory_order_relaxed);
        if (const uint32_t now = struck_.load(std::memory_order_acquire); now != heard_) {
            heard_ = now;
            const float hard = hard_.load(std::memory_order_relaxed);
            const bool light = light_.load(std::memory_order_relaxed);
            Voice& v = knocks_[size_t(knock_ ^= 1)];
            v = {next(light ? kind_.taps : kind_.stops, light ? last_[2] : last_[1]), 0, 0.94f + 0.12f * chance()};
            loud_[size_t(knock_)] = (light ? kind_.tap : kind_.stop) * std::pow(std::clamp(hard, 0.0f, 1.0f), 0.8f);
        }
        if (want <= 0 && level_ < 1e-4f && !knocks_[0].clip.at && !knocks_[1].clip.at) { level_ = pace_ = soon_ = 0, creaks_ = {}, grains_ = {}; return; }
        const float left = std::sqrt(0.5f - 0.35f * side), right = std::sqrt(0.5f + 0.35f * side), per = 1 / rate;
        const float follow = 1 - std::exp(-1 / (0.015f * rate)), rises = 1 - std::exp(-1 / (0.008f * rate)), falls = 1 - std::exp(-1 / (0.045f * rate));
        for (int i = 0; i < frames; i++) {
            pace_ += (want - pace_) * follow;
            const float quick = std::min(pace_ / kFull, 1.0f), loud = want > 0 ? 0.12f + 0.88f * std::pow(quick, 0.6f) : 0;
            level_ += (loud - level_) * (loud > level_ ? rises : falls);
            float sum = 0;
            if (level_ > 1e-4f && kind_.grain > 0) {
                const float step = per * kind_.low * (kind_.slow + (kind_.fast - kind_.slow) * std::sqrt(quick));
                if ((soon_ -= per) <= 0) { // (three at any time, never quite as far apart: evenly they would hum)
                    soon_ += kind_.grain * (0.25f + 0.1667f * chance());
                    Grain& g = grains_[size_t(grain_ = (grain_ + 1) % int(grains_.size()))];
                    g = {{next(kind_.moves, last_[0]), 0, 0.95f + 0.1f * chance()}, 0};
                    g.voice.at = chance() * std::max(float(g.voice.clip.count) - kind_.grain * g.voice.clip.rate * kind_.low * kind_.fast * 1.06f, 0.0f);
                }
                for (Grain& g : grains_) if (g.voice.clip.at) {
                    sum += g.voice.take(step) * (0.5f - 0.5f * std::cos(6.2831853f * g.gone));
                    if ((g.gone += per / kind_.grain) >= 1) g.voice.clip = {};
                }
                sum *= level_ * kind_.loud;
            } else if (level_ > 1e-4f) {
                Voice* now = &creaks_[size_t(creak_)];
                if (!now->clip.at || now->left() < kOver * 1.3f) { // (it is over, or nearly: the next one comes in)
                    if (want > 0) creak_ ^= 1, now = &creaks_[size_t(creak_)], *now = {next(kind_.moves, last_[0]), 0, 0.96f + 0.08f * chance()};
                }
                const float step = per * kind_.low * (kind_.slow + (kind_.fast - kind_.slow) * std::sqrt(quick));
                for (Voice& v : creaks_) if (v.clip.at) {
                    const float ends = std::min(v.left() / kOver, 1.0f), begins = std::min(v.at / (0.005f * v.clip.rate), 1.0f);
                    sum += v.take(step) * begins * std::max(ends, 0.0f);
                }
                sum *= level_ * kind_.loud;
            } else creaks_ = {}, grains_ = {}, soon_ = 0;
            for (size_t k = 0; k < 2; k++) if (knocks_[k].clip.at) sum += knocks_[k].take(per * kind_.low) * loud_[k];
            sum = std::tanh(sum);
            out[2 * i] += sum * left, out[2 * i + 1] += sum * right;
        }
    }

private:
    struct Voice {
        Clip clip;
        float at = 0, quick = 1;
        float left() const { return (float(clip.count) - at) / clip.rate; }
        float take(float seconds) {
            const int i = int(at);
            if (i + 1 >= clip.count) { clip = {}; return 0; }
            const float part = at - float(i), a = clip.at[i], b = clip.at[i + 1];
            at += seconds * clip.rate * quick;
            return (a + (b - a) * part) / 32768;
        }
    };
    struct Grain { Voice voice; float gone = 0; }; // gone: how much of it, 0..1
    Clip next(const Clips& of, int& last) { // any but the one before
        if (of.count <= 0) return {};
        if (of.count == 1) return of.is[0];
        const int n = std::min(int(chance() * float(of.count - (last >= 0))), of.count - 1);
        last = last >= 0 && n >= last ? n + 1 : n;
        return of.is[last];
    }
    float chance() { seed_ = seed_ * 1664525u + 1013904223u; return float(seed_ >> 8) * (1.0f / 16777216.0f); }

    Kind kind_;
    std::atomic<float> said_{-100}, speed_{0}, side_{0}, hard_{0};
    std::atomic<bool> light_{false};
    std::atomic<uint32_t> struck_{0};
    // The thread of sound's own:
    uint32_t heard_ = 0, seed_ = 22222;
    int creak_ = 0, knock_ = 0, last_[3] = {-1, -1, -1};
    float pace_ = 0, level_ = 0, loud_[2] = {};
    std::array<Voice, 2> creaks_{}, knocks_{};
    std::array<Grain, 6> grains_{};
    float soon_ = 0; // seconds until the next one
    int grain_ = 0;
};

// What moves, told to its Creak once a frame: as it goes, as it comes to its stop, back to its rest, or is taken hold of.
class Going {
public:
    // moves: it is not at its rest, or can be moved; angle: from `rest` to `end`; holder: the hand that has it, -1: none.
    void frame(Creak& c, bool moves, float angle, float rest, float end, int holder, float side, float dt) {
        const float step = angle - std::exchange(angle_, angle), fast = dt > 0 ? std::abs(step) / dt : 0;
        const bool went = std::abs(step) < Creak::kJump, moved = std::exchange(moved_, moves), took = holder >= 0 && std::exchange(holder_, holder) < 0;
        holder_ = holder;
        if (went && step > 0 && moves && angle >= end - 0.002f) c.strikes(std::clamp(fast / 6, c.least(), 1.0f));
        else if (went && step < 0 && moved && angle <= rest + 0.002f) c.strikes(std::clamp(fast / 12, 0.1f, 0.4f)); // (moved: one that was only left behind falls nowhere)
        else if (took) c.strikes(0.8f, true);
        if (moves) c.moves(angle, dt, side); else c.still();
    }

private:
    float angle_ = 0;
    int holder_ = -1;
    bool moved_ = false;
};

} // namespace iso
