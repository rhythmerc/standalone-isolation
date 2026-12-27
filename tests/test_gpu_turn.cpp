#include "render/gpu_turn.h"

#include "test_framework.h"

#include <atomic>
#include <thread>

using iso::GpuTurn;
using iso::GpuTurns;

// One thread draws, one makes a level: they never give work at the same time, and all of it gets done.
TEST(gpu_turns_are_never_two_at_once) {
    GpuTurns turns;
    std::atomic<int> at_it{0}, both{0};
    std::atomic<bool> done{false};
    int given = 0;
    std::thread other([&] {
        turns.follow();
        for (int i = 0; i < 400; i++) {
            const GpuTurn turn, within;
            both += at_it.fetch_add(1) != 0;
            given++;
            if (i % 50 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(3)); // (longer than it is let)
            at_it--;
        }
        done = true, turns.end();
    });
    while (!done) {
        { const GpuTurn turn; both += at_it.fetch_add(1) != 0, std::this_thread::yield(), at_it--; } // (behind nobody: never waits)
        turns.let(std::chrono::milliseconds(1));
    }
    other.join();
    CHECK(both == 0);
    CHECK(given == 400);
}

// The level is needed before it is ready: it is let as often as it likes, also if it stops half way.
TEST(gpu_turns_let_all_ends_with_the_other) {
    for (const bool fails : {false, true}) {
        GpuTurns turns;
        int given = 0;
        std::thread other([&] {
            turns.follow();
            try { for (int i = 0; i < 100; i++) { const GpuTurn turn; if (fails && i == 40) throw i; given++; } } catch (int) {}
            turns.end();
        });
        turns.let_all(), other.join();
        CHECK(given == (fails ? 40 : 100));
        turns.let(std::chrono::milliseconds(1)); // (nobody left: no wait)
    }
}
