#pragma once

// The game, running in this process on a thread of its own, and the scenes it hands over (docs/SCENE.md, docs/QUEST.md). Its
// code is the player's own, recompiled (tools/recomp): a folder of libraries, none of them part of this program.

#include "scene/live.h"
#include "viewer/touch_pad.h"

#include <mutex>
#include <string>
#include <vector>

namespace iso {

class GameHost {
public:
    struct Scene { LiveFrame frame; std::vector<LiveObject> changed; std::vector<uint64_t> removed; std::vector<float> bones; std::vector<LivePart> parts; std::vector<LiveCloud> clouds; std::vector<LivePuff> puffs; LiveLists lists() const { return {changed.data(), removed.data(), bones.data(), parts.data(), clouds.data(), puffs.data()}; } };

    // `libraries`: libgame.so, lifted.so and the rest; `player`: the install (bin, lib, share); `settings`: NAME=VALUE for it.
    // Throws when it cannot start. One a process, and it stays until the process ends.
    static GameHost& start(const std::string& libraries, const std::string& player, const std::vector<std::string>& settings, void* screen = nullptr);

    // Its interface, drawn into `screen` (an ANativeWindow): whether its last frame had any.
    bool interface_shown() const;

    // The scenes since the last call, in their order: each says only what changed.
    std::vector<Scene> take();

    // The films on the level's monitors: their new pictures since the last call (without pixels: that film is over).
    struct Film { LiveFilm is; int width, height; std::vector<uint8_t> rgba; };
    std::vector<Film> films();

    // The player's controller, as it is now.
    void pad(const Pad& pad);
    // Where she looks and walks, when that is ours to say.
    void head(const LiveHead& head);
    void sound(const char* event); // one of its own (tools/recomp/runtime/sounds.h)
    void jump(const std::string& level, const std::string& start); // a level begun anew at one of its starts (levels.h), on a copy of the saves
    void heard(bool spatial, int ears, int walls, int singly); // how its sound is (debug_panel.h, Sound)
    void pace(double frames); // so many of the game's frames a second, at most

private:
    static void scene(const LiveFrame* frame, const LiveLists* lists);
    std::mutex lock_;
    static void film(const LiveFilm* is, int width, int height, const uint8_t* rgba);
    std::vector<Scene> waiting_;
    std::vector<Film> films_;
};

} // namespace iso
