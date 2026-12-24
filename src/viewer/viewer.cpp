// The map viewer: a level of the player's install in a window. WASD and the mouse or a gamepad; Space and Ctrl up and
// down, Shift faster, - and = the exposure, L the lights off. --shot takes a picture and ends. --xr: in the headset, the
// left stick to move where the head looks, the right one to turn and to rise and sink.
#include "render/level_renderer.h"
#if GT3R_XR
#include "xr/xr_session.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace iso;

namespace {
struct Options { std::filesystem::path level; std::string shot; gr::Vec3 at; float heading = 0, pitch = 0; int width = 1600, height = 900, msaa = 4, frames = 0, foveation = 0; float eye_scale = 1; bool xr = false, half_rate = true; Look look; };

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
        else if (a == "--xr") o.xr = true;
        else if (a == "--full-rate") o.half_rate = false;
        else if (a == "--eye-scale") o.eye_scale = std::strtof(next(), nullptr);
        else if (a == "--foveation") o.foveation = std::atoi(next());
        else if (a == "--albedo") o.look.albedo = true;
        else if (a[0] == '-') throw std::runtime_error("unknown option " + a);
        else o.level = a;
    }
    if (o.level.empty()) throw std::runtime_error("viewer <level folder> [--at x,y,z] [--heading d] [--pitch d] [--exposure e] [--ambient a] [--albedo] [--shot out.ppm] [--xr [--full-rate] [--eye-scale s] [--foveation 0..3]]");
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

void write_picture(gr::GpuContext& gpu, const Target& t, const std::string& path, Uint32 layer = 0, bool blue_first = false) {
    SDL_GPUDevice* device = gpu.device();
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, Uint32(t.w * t.h * 4), 0};
    SDL_GPUTransferBuffer* down = SDL_CreateGPUTransferBuffer(device, &ti);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion from{};
    from.texture = t.color; from.layer = layer; from.w = Uint32(t.w); from.h = Uint32(t.h); from.d = 1;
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
    for (size_t i = 0; i < size_t(t.w) * size_t(t.h); i++) {
        const char rgb[3] = {char(px[i * 4 + (blue_first ? 2 : 0)]), char(px[i * 4 + 1]), char(px[i * 4 + (blue_first ? 0 : 2)])};
        out.write(rgb, 3);
    }
    SDL_UnmapGPUTransferBuffer(device, down);
    SDL_ReleaseGPUTransferBuffer(device, down);
}

#if GT3R_XR
int run_headset(Options& o) {
    gr::GpuOptions go;
    go.xr = go.xr_multiview = true;
    go.msaa = o.msaa;
    go.anisotropy = 4;
    const std::unique_ptr<gr::GpuContext> gpu = gr::GpuContext::create(nullptr, go);
    if (!gpu || !gpu->xr()) throw std::runtime_error(std::string("no headset: ") + SDL_GetError());
    gt3r::xr::Settings settings;
    settings.refresh_hz = 72;
    settings.eye_scale = o.eye_scale;
    settings.foveation = o.foveation;
    settings.half_rate = o.half_rate;
    const std::unique_ptr<gt3r::xr::Session> session = gt3r::xr::Session::create(gpu->device(), gpu->renderer2d(), gpu->xr_request(), settings);
    if (!session) throw std::runtime_error("no VR session");
    if (!session->multiview()) throw std::runtime_error("the device cannot draw both eyes in a pass");
    SDL_GPUDevice* device = gpu->device();
    const SDL_GPUTextureFormat format = session->eye_format();
    const int w = session->eye(0).width, h = session->eye(0).height;
    o.look.srgb_target = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    LevelRenderer level(*gpu, o.level, format, gpu->depth_format(), gpu->sample_count(), 2);
    std::printf("%s; eyes %d x %d, %s\n", session->runtime_name().c_str(), w, h, level.summary().c_str());
    auto both_eyes = [&](SDL_GPUTextureFormat f, SDL_GPUTextureUsageFlags usage, SDL_GPUSampleCount samples) {
        const SDL_GPUTextureCreateInfo i{SDL_GPU_TEXTURETYPE_2D_ARRAY, f, usage, Uint32(w), Uint32(h), 2, 1, samples, 0};
        SDL_GPUTexture* t = SDL_CreateGPUTexture(device, &i);
        if (!t) throw std::runtime_error(SDL_GetError());
        return t;
    };
    SDL_GPUTexture* samples = gpu->msaa() > 1 ? both_eyes(format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, gpu->sample_count()) : nullptr;
    SDL_GPUTexture* depth = both_eyes(gpu->depth_format(), SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, gpu->sample_count());
    SDL_GPUTexture* shot = o.shot.empty() ? nullptr : both_eyes(format, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, SDL_GPU_SAMPLECOUNT_1);
    SDL_Gamepad* pad = nullptr;
    bool turned = false, open = true;
    int drawn = 0;
    double app_ms = 0, record_ms = 0;
    int loads = 0;
    size_t draws = 0;
    const int most = o.shot.empty() ? o.frames : std::max(o.frames, 10);
    while (open && !session->exit_requested() && (most == 0 || drawn < most)) {
        session->poll();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) open = false;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) SDL_CloseGamepad(pad), pad = nullptr;
        }
        if (!session->begin_frame()) { SDL_Delay(5); continue; }
        const float dt = float(session->frame_interval()) * float(session->refreshes_per_frame());
        session->update_input(dt, false);
        auto stick = [&](SDL_GamepadAxis a) { const float v = pad ? float(SDL_GetGamepadAxis(pad, a)) / 32767 : 0; return std::abs(v) < 0.15f ? 0.0f : v; };
        const float turn = stick(SDL_GAMEPAD_AXIS_RIGHTX);
        if (std::abs(turn) > 0.6f && !turned) o.heading += turn > 0 ? 30.0f : -30.0f, turned = true;
        if (std::abs(turn) < 0.3f) turned = false;
        // The seat: its origin at `at`, facing the heading. A seated point's z runs backwards, the game's ahead.
        const float r = o.heading * 0.0174533f;
        auto to_world = [&](const gr::Vec3& v) { return gr::Vec3{std::cos(r) * v.x - std::sin(r) * v.z, v.y, -std::sin(r) * v.x - std::cos(r) * v.z}; };
        const gr::Mat4 head = session->head().matrix();
        const gr::Vec3 ahead = gr::normalize(to_world({-head.at(0, 2), 0, -head.at(2, 2)})), right{ahead.z, 0, -ahead.x};
        const float speed = 2.5f * dt;
        o.at = o.at + ahead * (-stick(SDL_GAMEPAD_AXIS_LEFTY) * speed) + right * (stick(SDL_GAMEPAD_AXIS_LEFTX) * speed);
        o.at.y -= stick(SDL_GAMEPAD_AXIS_RIGHTY) * speed;

        SDL_GPUTexture* target = session->eyes_valid() ? session->eye_array() : nullptr;
        if (target) {
            Views views;
            views.count = 2;
            const gr::Mat4 seated = gr::scale({1, 1, -1}) * gr::rotate_y(-r) * gr::translate(-o.at);
            for (int i = 0; i < 2; i++) {
                const gt3r::xr::Eye& eye = session->eye(i);
                views.view_proj[i] = eye.projection(0.05f, 2000) * gr::inverse(eye.pose.matrix()) * seated;
                views.eye[i] = o.at + to_world(eye.pose.pos);
            }
            const Uint64 began = SDL_GetTicksNS();
            auto pass_into = [&](SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* into, bool foveated) {
                SDL_GPUColorTargetInfo c{};
                c.texture = samples ? samples : into;
                c.load_op = SDL_GPU_LOADOP_CLEAR;
                c.clear_color = {0, 0, 0, 1};
                c.store_op = samples ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE;
                c.resolve_texture = samples ? into : nullptr;
                SDL_GPUDepthStencilTargetInfo d{};
                d.texture = depth;
                d.load_op = SDL_GPU_LOADOP_CLEAR;
                d.store_op = SDL_GPU_STOREOP_DONT_CARE;
                d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
                d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
                if (foveated) session->use_foveation(cmd);
                SDL_GPURenderPass* pass = SDL_BeginGPURenderPassWithViews(cmd, &c, 1, &d, 2);
                if (!pass) throw std::runtime_error(SDL_GetError());
                draws += level.draw(cmd, pass, views, o.look).batches;
                SDL_EndGPURenderPass(pass);
            };
            SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
            level.prepare(cmd, views);
            pass_into(cmd, target, true);
            record_ms += double(SDL_GetTicksNS() - began) / 1e6;
            drawn++;
            if (shot && drawn == most) pass_into(cmd, shot, false);
            SDL_SubmitGPUCommandBuffer(cmd);
            session->submit_stereo();
        }
        if (const auto load = session->gpu_load(); load.app_ms > 0) app_ms += load.app_ms, loads++;
        if (drawn && drawn % 360 == 0) SDL_Log("viewer: GPU %.1f ms, recording %.2f ms a frame, %zu draws; --at %.2f,%.2f,%.2f --heading %.0f", loads ? app_ms / loads : -1.0, record_ms / drawn, draws / size_t(drawn), double(o.at.x), double(o.at.y), double(o.at.z), double(o.heading));
        SDL_SetRenderTarget(gpu->renderer2d(), session->canvas()); // (the panel in front: empty)
        SDL_SetRenderDrawColor(gpu->renderer2d(), 0, 0, 0, 0);
        SDL_RenderClear(gpu->renderer2d());
        SDL_SetRenderTarget(gpu->renderer2d(), nullptr);
        SDL_RenderPresent(gpu->renderer2d());
        gpu->frame_presented();
        session->end_frame();
    }
    SDL_WaitForGPUIdle(device);
    std::printf("%d frames, %zu draws a frame, recording %.2f ms\n", drawn, drawn ? draws / size_t(drawn) : 0, drawn ? record_ms / drawn : 0);
    if (shot) for (int eye = 0; eye < 2; eye++) {
        Target t;
        t.color = shot; t.w = w; t.h = h;
        write_picture(*gpu, t, o.shot + (eye ? ".right.ppm" : ".left.ppm"), Uint32(eye), format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM);
    }
    for (SDL_GPUTexture* t : {samples, depth, shot}) if (t) SDL_ReleaseGPUTexture(device, t);
    if (pad) SDL_CloseGamepad(pad);
    return 0;
}
#endif
} // namespace

int main(int argc, char** argv) try {
    Options o = read_options(argc, argv);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
    if (o.xr) {
#if GT3R_XR
        const int status = run_headset(o);
        SDL_Quit();
        return status;
#else
        throw std::runtime_error("built without VR (GT3R_XR)");
#endif
    }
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
