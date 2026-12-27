#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace iso {

// A level is made on a thread of its own while frames are drawn. Making things is safe beside those, but not giving the GPU work: the
// headset's runtime uses the same queue as we do, without SDL's lock (OpenXR leaves it to us that nothing else does at the time). So the
// thread that draws lets the other one at it between two frames, and that one has a GpuTurn wherever it may give work: also as a texture
// is made, as SDL gives work for that at once. A thread that is behind nobody goes on as if this was not here.
class GpuTurns {
public:
    // The thread that draws, between two frames: the other one may, for as long as this, if it waits for that.
    void let(std::chrono::milliseconds most) {
        std::unique_lock lock(m_);
        if (!wants_) return;
        open_ = true, change_.notify_all();
        change_.wait_for(lock, most, [&] { return ended_; });
        open_ = false;
        change_.wait(lock, [&] { return !inside_; });
    }
    // As often as it likes, until it is done.
    void let_all() {
        std::unique_lock lock(m_);
        open_ = true, change_.notify_all();
        change_.wait(lock, [&] { return ended_; });
    }
    // The other thread: from here on it is behind these, until its end.
    void follow() { behind_ = this; }
    void end() {
        behind_ = nullptr;
        const std::lock_guard lock(m_);
        ended_ = true, change_.notify_all();
    }

private:
    friend class GpuTurn;
    std::mutex m_;
    std::condition_variable change_;
    int wants_ = 0;
    bool open_ = false, inside_ = false, ended_ = false;
    static inline thread_local GpuTurns* behind_ = nullptr;
    static inline thread_local int deep_ = 0; // (one within another is the same)
};

class GpuTurn {
public:
    GpuTurn() : of_(GpuTurns::behind_) {
        if (!of_ || GpuTurns::deep_++) return;
        std::unique_lock lock(of_->m_);
        of_->wants_++;
        of_->change_.wait(lock, [&] { return of_->open_; });
        of_->wants_--, of_->inside_ = true;
    }
    ~GpuTurn() {
        if (!of_ || --GpuTurns::deep_) return;
        const std::lock_guard lock(of_->m_);
        of_->inside_ = false, of_->change_.notify_all();
    }
    GpuTurn(const GpuTurn&) = delete;
    GpuTurn& operator=(const GpuTurn&) = delete;

private:
    GpuTurns* of_;
};

} // namespace iso
