// The map viewer: a level of the player's install in a window. WASD and the mouse or a gamepad; Space and Ctrl up and
// down, Shift faster, - and = the exposure, L the lights off. --shot takes a picture and ends.
#include "render/level_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace iso;

namespace {
struct Options { std::filesystem::path level; std::string shot; gr::Vec3 at; float heading = 0, pitch = 0; int width = 1600, height = 900, msaa = 4, frames = 0; Look look; };

Options read_options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&] { if (++i >= argc) throw std::runtime_error(a + " needs a value"); return argv[i]; };
        if (a == "--shot") o.shot = next();
        else if (a == "--at") { if (std::sscanf(next(), "%f,%f,%f", &o.at.x, &o.at.y, &o.at.z) != 3) throw std::runtime_error("--at x,y,z"); }
        else if (a == "--heading") o.heading = std::strtof(next(), nullptr);
        else if (a == "--pitch") o.pitch = std::strtof(next(), nullptr);
        else if (a == "--exposure") o.look.exposure = std::strtof(next(), nullptr);
        else if (a == "--ambient") o.look.ambient = std::strtof(next(), nullptr);
        else if (a == "--msaa") o.msaa = std::atoi(next());
        else if (a == "--frames") o.frames = std::atoi(next());
        else if (a == "--size") { if (std::sscanf(next(), "%dx%d", &o.width, &o.height) != 2) throw std::runtime_error("--size WxH"); }
        else if (a == "--albedo") o.look.albedo = true;
        else if (a[0] == '-') throw std::runtime_error("unknown option " + a);
        else o.level = a;
    }
    if (o.level.empty()) throw std::runtime_error("viewer <level folder> [--at x,y,z] [--heading d] [--pitch d] [--exposure e] [--ambient a] [--albedo] [--shot out.ppm]");
    return o;
}

// The game's world is left-handed, y up, at heading 0 looking along z; the engine's views are right-handed.
Views view_from(gr::Vec3 eye, float heading, float pitch, float aspect) {
    const float h = heading * 0.0174533f, p = pitch * 0.0174533f;
    Views v;
    v.eye[0] = eye;
    v.view_proj[0] = gr::perspective(1.22f, aspect, 0.05f, 2000) * gr::scale({1, 1, -1}) * gr::rotate_x(p) * gr::rotate_y(-h) * gr::translate(-eye);
    return v;
}

struct Target {
    SDL_GPUTexture *color = nullptr, *samples = nullptr, *depth = nullptr;
    int w = 0, h = 0;
    void release(SDL_GPUDevice* d) { for (auto** t : {&color, &samples, &depth}) { if (*t) SDL_ReleaseGPUTexture(d, *t); *t = nullptr; } }
    void make(gr::GpuContext& gpu, int width, int height) {
        release(gpu.device());
        w = width; h = height;
        auto texture = [&](SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage, SDL_GPUSampleCount count) {
            SDL_GPUTextureCreateInfo i{SDL_GPU_TEXTURETYPE_2D, format, usage, Uint32(w), Uint32(h), 1, 1, count, 0};
            SDL_GPUTexture* t = SDL_CreateGPUTexture(gpu.device(), &i);
            if (!t) throw std::runtime_error(SDL_GetError());
            return t;
        };
        color = texture(gr::GpuContext::kColorFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1);
        if (gpu.msaa() > 1) samples = texture(gr::GpuContext::kColorFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, gpu.sample_count());
        depth = texture(gpu.depth_format(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, gpu.sample_count());
    }
};

DrawStats draw(SDL_GPUCommandBuffer* cmd, LevelRenderer& level, const Target& t, const Views& views, const Look& look) {
    level.prepare(cmd, views);
    SDL_GPUColorTargetInfo c{};
    c.texture = t.samples ? t.samples : t.color;
    c.load_op = SDL_GPU_LOADOP_CLEAR;
    c.clear_color = {0, 0, 0, 1};
    c.store_op = t.samples ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
    c.resolve_texture = t.samples ? t.color : nullptr;
    SDL_GPUDepthStencilTargetInfo d{};
    d.texture = t.depth;
    d.load_op = SDL_GPU_LOADOP_CLEAR;
    d.store_op = SDL_GPU_STOREOP_DONT_CARE;
    d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &c, 1, &d);
    if (!pass) throw std::runtime_error(SDL_GetError());
    const DrawStats stats = level.draw(cmd, pass, views, look);
    SDL_EndGPURenderPass(pass);
    return stats;
}

void write_picture(gr::GpuContext& gpu, const Target& t, const std::string& path) {
    SDL_GPUDevice* device = gpu.device();
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, Uint32(t.w * t.h * 4), 0};
    SDL_GPUTransferBuffer* down = SDL_CreateGPUTransferBuffer(device, &ti);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion from{};
    from.texture = t.color; from.w = Uint32(t.w); from.h = Uint32(t.h); from.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = down;
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_WaitForGPUIdle(device);
    const auto* px = static_cast<const Uint8*>(SDL_MapGPUTransferBuffer(device, down, false));
    if (!px) throw std::runtime_error(SDL_GetError());
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << t.w << " " << t.h << "\n255\n";
    for (size_t i = 0; i < size_t(t.w) * size_t(t.h); i++) out.write(reinterpret_cast<const char*>(px + i * 4), 3);
    SDL_UnmapGPUTransferBuffer(device, down);
    SDL_ReleaseGPUTransferBuffer(device, down);
}
} // namespace

int main(int argc, char** argv) try {
    Options o = read_options(argc, argv);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
    SDL_Window* window = SDL_CreateWindow("standalone-isolation", o.width, o.height, SDL_WINDOW_RESIZABLE | (o.shot.empty() ? 0 : SDL_WINDOW_HIDDEN));
    if (!window) throw std::runtime_error(SDL_GetError());
    gr::GpuOptions go;
    go.msaa = o.msaa;
    go.anisotropy = 8;
    {
        const std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(window, go);
        if (!gpu || gpu->gles()) throw std::runtime_error(std::string("no SDL_GPU device: ") + SDL_GetError());
        const Uint64 began = SDL_GetTicksNS();
        LevelRenderer level(*gpu, o.level, gr::GpuContext::kColorFormat, gpu->depth_format(), gpu->sample_count(), 1);
        std::printf("read in %.1f s: %s\n", double(SDL_GetTicksNS() - began) / 1e9, level.summary().c_str());
        Target target;
        if (!o.shot.empty()) {
            target.make(*gpu, o.width, o.height);
            DrawStats stats;
            const Views views = view_from(o.at, o.heading, o.pitch, float(o.width) / float(o.height));
            const int frames = std::max(o.frames, 1);
            Uint64 start = 0;
            for (int f = 0; f <= frames; f++) { // (the first, which also builds, left out of the time)
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                stats = draw(cmd, level, target, views, o.look);
                SDL_SubmitGPUCommandBuffer(cmd);
                SDL_WaitForGPUIdle(gpu->device());
                if (f == 0) start = SDL_GetTicksNS();
            }
            std::printf("%zu draws, %zu instances, %.2fM triangles, %.2f ms a frame (CPU and GPU in turn)\n", stats.batches, stats.instances, double(stats.triangles) / 1e6,
                        double(SDL_GetTicksNS() - start) / 1e6 / frames);
            write_picture(*gpu, target, o.shot);
        } else {
            SDL_SetWindowRelativeMouseMode(window, true);
            SDL_Gamepad* pad = nullptr;
            SDL_Texture* shown = nullptr;
            Uint64 last = SDL_GetTicksNS();
            for (bool open = true; open;) {
                SDL_Event e;
                while (SDL_PollEvent(&e)) {
                    if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)) open = false;
                    if (e.type == SDL_EVENT_MOUSE_MOTION) { o.heading += e.motion.xrel * 0.12f; o.pitch -= e.motion.yrel * 0.12f; }
                    if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
                    if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) SDL_CloseGamepad(pad), pad = nullptr;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_EQUALS) o.look.exposure *= 1.25f;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_MINUS) o.look.exposure /= 1.25f;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_L) o.look.albedo = !o.look.albedo;
                    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_P) std::printf("--at %.2f,%.2f,%.2f --heading %.1f --pitch %.1f\n", double(o.at.x), double(o.at.y), double(o.at.z), double(o.heading), double(o.pitch));
                }
                const Uint64 now = SDL_GetTicksNS();
                const float dt = std::min(float(now - last) / 1e9f, 0.1f);
                last = now;
                auto stick = [&](SDL_GamepadAxis a) { const float v = pad ? float(SDL_GetGamepadAxis(pad, a)) / 32767 : 0; return std::abs(v) < 0.15f ? 0 : v; };
                const bool* keys = SDL_GetKeyboardState(nullptr);
                auto pair = [&](SDL_Scancode more, SDL_Scancode less) { return float(keys[more]) - float(keys[less]); };
                o.heading += stick(SDL_GAMEPAD_AXIS_RIGHTX) * 120 * dt;
                o.pitch = std::clamp(o.pitch - stick(SDL_GAMEPAD_AXIS_RIGHTY) * 90 * dt, -89.0f, 89.0f);
                const float h = o.heading * 0.0174533f, p = o.pitch * 0.0174533f, speed = (keys[SDL_SCANCODE_LSHIFT] ? 12.0f : 3.0f) * dt;
                const float ahead = pair(SDL_SCANCODE_W, SDL_SCANCODE_S) - stick(SDL_GAMEPAD_AXIS_LEFTY), across = pair(SDL_SCANCODE_D, SDL_SCANCODE_A) + stick(SDL_GAMEPAD_AXIS_LEFTX);
                o.at = o.at + gr::Vec3{std::sin(h) * std::cos(p), std::sin(p), std::cos(h) * std::cos(p)} * (ahead * speed) + gr::Vec3{std::cos(h), 0, -std::sin(h)} * (across * speed);
                o.at.y += pair(SDL_SCANCODE_SPACE, SDL_SCANCODE_LCTRL) * speed;
                int w = 0, hh = 0;
                SDL_GetWindowSizeInPixels(window, &w, &hh);
                if (w != target.w || hh != target.h) {
                    if (shown) SDL_DestroyTexture(shown);
                    SDL_WaitForGPUIdle(gpu->device());
                    target.make(*gpu, std::max(w, 1), std::max(hh, 1));
                    shown = gr::wrap_texture(gpu->renderer2d(), target.color, target.w, target.h);
                }
                SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu->device());
                draw(cmd, level, target, view_from(o.at, o.heading, o.pitch, float(target.w) / float(target.h)), o.look);
                SDL_SubmitGPUCommandBuffer(cmd);
                SDL_RenderTexture(gpu->renderer2d(), shown, nullptr, nullptr);
                SDL_RenderPresent(gpu->renderer2d());
                gpu->frame_presented();
            }
            if (shown) SDL_DestroyTexture(shown);
            if (pad) SDL_CloseGamepad(pad);
        }
        SDL_WaitForGPUIdle(gpu->device());
        target.release(gpu->device());
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
} catch (const std::exception& e) {
    return std::fprintf(stderr, "viewer: %s\n", e.what()), 1;
}
