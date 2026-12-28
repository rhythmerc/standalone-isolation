#pragma once

// What is heard at MU-TH-UR's console: what greets who enters her room, the keys, how she comes up, and the rattle while her words appear. All of it is the game's own recordings, from the player's copy
// (klang/tasten.py puts them into keys.bin; without it all is silent). At the ears; the device is open only while someone is in the room.

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <vector>

namespace iso {

class MotherSound {
public:
    static constexpr int kRate = 48000;
    explicit MotherSound(const std::filesystem::path& folder);
    ~MotherSound();
    MotherSound(const MotherSound&) = delete;
    MotherSound& operator=(const MotherSound&) = delete;

    void on(bool is);
    void enters();                       // someone comes into the room
    void key(bool large);                // one is pressed: the space bar and the like are large
    void boots(bool is);                 // she comes up, from the start of it; false: it fades, if it is not over
    void prints(bool is);                // her words appear
    void mix(float* stereo, int frames); // what is heard next (the device asks for it, in a thread of its own)

private:
    using Sound = std::vector<float>;
    struct Voice { const Sound* sound = nullptr; size_t at = 0; float loud = 0; };
    struct Run { Sound sound; size_t at = 0; float loud = 0; bool is = false; }; // goes on until told: how loud it is now
    void begin(const Sound& s, float loud); // (with the lock held)
    std::vector<Sound> keys_, large_;
    Sound near_;
    Run boot_, text_;
    std::array<Voice, 12> voices_;
    std::mutex lock_;
    size_t turn_ = 0;
    struct Device;
    std::unique_ptr<Device> device_;
};

} // namespace iso
