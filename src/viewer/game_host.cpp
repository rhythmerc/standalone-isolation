#include "viewer/game_host.h"

#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <pthread.h>
#include <stdexcept>

namespace iso {
namespace {
GameHost host;
std::string given[3];
int (*run)(int, char**, void (*)(const LiveFrame*, const LiveLists*));
void (*say_pad)(const int16_t*, uint32_t);
unsigned (*screen_shown)(int*);
void (*say_head)(const LiveHead*);
void (*say_pace)(double);
void (*say_heard)(int, int, int, int);
void (*say_jump)(const char*, const char*);
void (*say_sound)(const char*);
} // namespace

GameHost& GameHost::start(const std::string& libraries, const std::string& player, const std::vector<std::string>& settings, void* screen) {
    if (run) throw std::runtime_error("the game runs already");
    for (const std::string& s : settings)
        if (const size_t at = s.find('='); at != std::string::npos) setenv(s.substr(0, at).c_str(), s.substr(at + 1).c_str(), 1);
    void* const library = dlopen((libraries + "/libgame.so").c_str(), RTLD_NOW);
    if (!library) throw std::runtime_error(dlerror());
    run = reinterpret_cast<decltype(run)>(dlsym(library, "game_run"));
    if (!run) throw std::runtime_error("libgame.so without game_run");
    say_head = reinterpret_cast<decltype(say_head)>(dlsym(library, "game_head"));
    say_sound = reinterpret_cast<decltype(say_sound)>(dlsym(library, "game_sound"));
    say_jump = reinterpret_cast<decltype(say_jump)>(dlsym(library, "game_jump"));
    if (void* const player_parts = dlopen((libraries + "/libplayer.so").c_str(), RTLD_NOW)) {
        say_pad = reinterpret_cast<decltype(say_pad)>(dlsym(player_parts, "player_pad"));
        say_pace = reinterpret_cast<decltype(say_pace)>(dlsym(player_parts, "player_pace"));
        say_heard = reinterpret_cast<decltype(say_heard)>(dlsym(player_parts, "player_sound"));
        if (const auto films = reinterpret_cast<void (*)(void (*)(const LiveFilm*, int, int, const uint8_t*))>(dlsym(player_parts, "player_films"))) films(film);
        const auto give = reinterpret_cast<void (*)(void*)>(dlsym(player_parts, "player_screen"));
        if (give && screen) give(screen), screen_shown = reinterpret_cast<decltype(screen_shown)>(dlsym(player_parts, "player_screen_shown"));
    }
    if (!say_pad) say_pad = reinterpret_cast<decltype(say_pad)>(dlsym(library, "player_pad")); // (on the PC it is all one)
    given[0] = "game", given[1] = libraries, given[2] = player;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, size_t(16) << 20);
    pthread_t t;
    if (pthread_create(&t, &a, [](void*) -> void* {
            char* arguments[4] = {given[0].data(), given[1].data(), given[2].data(), nullptr};
            std::fprintf(stderr, "game: ended, %d\n", run(3, arguments, scene));
            return nullptr;
        }, nullptr)) throw std::runtime_error("no thread for the game");
    pthread_attr_destroy(&a);
    return host;
}

void GameHost::scene(const LiveFrame* frame, const LiveLists* l) {
    Scene s{*frame, {l->changed, l->changed + frame->changed}, {l->removed, l->removed + frame->removed}, {l->bones, l->bones + size_t(frame->bones) * 12}, {l->parts, l->parts + frame->parts}, {l->clouds, l->clouds + frame->clouds}, {l->puffs, l->puffs + frame->puffs}};
    const std::lock_guard held(host.lock_);
    host.waiting_.push_back(std::move(s));
}

void GameHost::pace(double frames) { if (say_pace) say_pace(frames); }

void GameHost::heard(bool spatial, int ears, int walls, int singly) { if (say_heard) say_heard(spatial, ears, walls, singly); }

void GameHost::film(const LiveFilm* is, int width, int height, const uint8_t* rgba) {
    Film f{*is, width, height, {}};
    if (rgba) f.rgba.assign(rgba, rgba + size_t(width) * size_t(height) * 4);
    const std::lock_guard held(host.lock_);
    std::erase_if(host.films_, [&](const Film& x) { return x.is.source == is->source && x.is.index == is->index; }); // (only the newest counts)
    host.films_.push_back(std::move(f));
}

std::vector<GameHost::Film> GameHost::films() {
    std::vector<Film> now;
    const std::lock_guard held(lock_);
    now.swap(films_);
    return now;
}

void GameHost::pad(const Pad& pad) { if (say_pad) say_pad(pad.axes, pad.buttons); }

void GameHost::head(const LiveHead& head) { if (say_head) say_head(&head); }

void GameHost::sound(const char* event) { if (say_sound) say_sound(event); }

void GameHost::jump(const std::string& level, const std::string& start) { if (say_jump) say_jump(("Production\\" + level).c_str(), start.c_str()); }

bool GameHost::interface_shown() const {
    int now = 0;
    if (screen_shown) screen_shown(&now);
    return now != 0;
}

std::vector<GameHost::Scene> GameHost::take() {
    std::vector<Scene> scenes;
    const std::lock_guard held(lock_);
    scenes.swap(waiting_);
    return scenes;
}

} // namespace iso
