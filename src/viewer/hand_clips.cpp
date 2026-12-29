// The recordings of hand_sounds.h, put into the program as they are (src/viewer/sounds, where each is from: its README.md).
#include "viewer/hand_sounds.h"

#define CLIP(name) \
    __asm__(".section .rodata\n.balign 4\n.globl iso_" #name "\n.hidden iso_" #name "\niso_" #name ":\n.incbin \"" ISO_SOUNDS "/" #name ".wav\", 44\n.globl iso_" #name "_end\n.hidden iso_" #name "_end\niso_" #name "_end:\n.previous\n"); \
    extern "C" __attribute__((visibility("hidden"))) const int16_t iso_##name[], iso_##name##_end[];
#define OF(name, rate) {iso_##name, int(iso_##name##_end - iso_##name), rate}

CLIP(lever_move_0)
CLIP(lever_stop_0)
CLIP(door_move_0)
CLIP(door_move_1)
CLIP(door_move_2)
CLIP(door_stop_0)
CLIP(door_stop_1)
CLIP(door_tap_0)

namespace iso {
namespace {
const Creak::Clip k_lever_move[] = {OF(lever_move_0, 44100)};
const Creak::Clip k_lever_stop[] = {OF(lever_stop_0, 44100)};
const Creak::Clip k_door_move[] = {OF(door_move_0, 24000), OF(door_move_1, 24000), OF(door_move_2, 24000)};
const Creak::Clip k_door_stop[] = {OF(door_stop_0, 24000), OF(door_stop_1, 24000)};
const Creak::Clip k_door_tap[] = {OF(door_tap_0, 24000)};
template <int N> constexpr Creak::Clips all(const Creak::Clip (&of)[N]) { return {of, N}; }
} // namespace
// One recording for a lever and, lower, for the generator's: its middle as it moves, its end for the blow. (No sound for the hand that takes it: only a door has one.)
const Creak::Kind HandSounds::kLever{.moves = all(k_lever_move), .stops = all(k_lever_stop), .slow = 0.9f, .fast = 1.1f, .loud = 0.6f, .stop = 0.8f, .grain = 0.06f, .least = 0.8f};
const Creak::Kind HandSounds::kPump{.moves = all(k_lever_move), .stops = all(k_lever_stop), .slow = 0.9f, .fast = 1.1f, .loud = 0.6f, .stop = 0.85f, .grain = 0.07f, .low = 0.78f, .least = 0.8f};
const Creak::Kind HandSounds::kDoor{.moves = all(k_door_move), .stops = all(k_door_stop), .taps = all(k_door_tap)};
} // namespace iso
