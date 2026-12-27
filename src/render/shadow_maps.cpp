#include "render/shadow_maps.h"
#include "render/gpu_turn.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace iso {

bool Beam::same(const Beam& o) const {
    auto near_by = [](const gr::Vec3& a, const gr::Vec3& b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) < 1e-4f; };
    return near_by(at, o.at) && near_by(across, o.across) && near_by(up, o.up) && near_by(along, o.along) && near == o.near && far == o.far;
}

bool Beam::touches(const gr::Vec3& center, float radius) const {
    const gr::Vec3 v = center - at;
    const float ahead = gr::dot(v, along);
    if (ahead < near - radius || ahead > far + radius) return false;
    const float x = std::abs(gr::dot(v, across)), y = std::abs(gr::dot(v, up));
    return x - ahead <= radius * std::sqrt(1 + gr::dot(across, across)) && y - ahead <= radius * std::sqrt(1 + gr::dot(up, up));
}

bool Beam::mirrored() const {
    const gr::Vec3 c{across.y * up.z - across.z * up.y, across.z * up.x - across.x * up.z, across.x * up.y - across.y * up.x};
    return gr::dot(c, along) < 0;
}

gr::Mat4 Beam::matrix() const {
    const float n = std::max(near, kNearest), f = std::max(far, n + 0.01f), k = f / (f - n);
    gr::Mat4 m;
    const auto row = [&](int r, const gr::Vec3& v, float scale, float more) {
        m.at(r, 0) = v.x * scale, m.at(r, 1) = v.y * scale, m.at(r, 2) = v.z * scale, m.at(r, 3) = -gr::dot(v, at) * scale + more;
    };
    row(0, across, 1, 0), row(1, up, 1, 0), row(2, along, k, -n * k), row(3, along, 1, 0);
    return m;
}

ShadowMaps::ShadowMaps(gr::GpuContext& gpu) : gpu_(gpu) {
    lamps_ = make(Uint32(lamp_side_ = ShadowOptions{}.lamp_side), kLayers);
    torch_ = make(Uint32(torch_side_ = ShadowOptions{}.torch_side), 1);
    SDL_GPUSamplerCreateInfo info{};
    info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
    info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.enable_compare = true;
    info.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    if (!(sampler_ = SDL_CreateGPUSampler(gpu.device(), &info))) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
    clear(-1, kLayers);
}

// Every layer lit until it is drawn (what a texture holds at first is anything).
void ShadowMaps::clear(int first, int end) {
    const GpuTurn turn;
    SDL_GPUCommandBuffer* const cmd = SDL_AcquireGPUCommandBuffer(gpu_.device());
    for (int k = first; k < end; k++) SDL_EndGPURenderPass(begin(cmd, {{}, k}));
    SDL_SubmitGPUCommandBuffer(cmd);
}

ShadowMaps::~ShadowMaps() {
    for (auto* t : {lamps_, torch_}) SDL_ReleaseGPUTexture(gpu_.device(), t);
    SDL_ReleaseGPUSampler(gpu_.device(), sampler_);
}

SDL_GPUTexture* ShadowMaps::make(Uint32 side, Uint32 layers) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY; // (the torch's too: one kind of sampler in the shaders)
    info.format = kFormat;
    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = info.height = side;
    info.layer_count_or_depth = layers;
    info.num_levels = 1;
    const GpuTurn turn;
    SDL_GPUTexture* const made = SDL_CreateGPUTexture(gpu_.device(), &info);
    if (!made) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
    return made;
}

SDL_GPURenderPass* ShadowMaps::begin(SDL_GPUCommandBuffer* cmd, const Map& map) {
    SDL_GPUDepthStencilTargetInfo d{};
    d.texture = map.layer < 0 ? torch_ : lamps_;
    d.layer = Uint8(std::max(map.layer, 0));
    d.clear_depth = 1;
    d.load_op = SDL_GPU_LOADOP_CLEAR, d.store_op = SDL_GPU_STOREOP_STORE;
    d.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE, d.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* const pass = SDL_BeginGPURenderPass(cmd, nullptr, 0, &d);
    if (!pass) throw std::runtime_error(std::string("shadows: ") + SDL_GetError());
    return pass;
}

const std::vector<ShadowMaps::Map>& ShadowMaps::plan(std::vector<Lamp>& lamps, const std::vector<std::array<float, 4>>& stirred, const ShadowOptions& options, bool all) {
    now_.clear();
    frame_++;
    if (options.torch_side != torch_side_) {
        SDL_GPUTexture* const made = make(Uint32(options.torch_side), 1);
        SDL_ReleaseGPUTexture(gpu_.device(), torch_); // (once the frames that use it are done)
        torch_ = made, torch_side_ = options.torch_side;
    }
    if (options.lamp_side != lamp_side_) {
        SDL_GPUTexture* const made = make(Uint32(options.lamp_side), kLayers);
        SDL_ReleaseGPUTexture(gpu_.device(), lamps_);
        lamps_ = made, lamp_side_ = options.lamp_side;
        clear(0, kLayers);
        std::fill(slots_.begin(), slots_.end(), Slot{});
    }
    std::sort(lamps.begin(), lamps.end(), [](const Lamp& a, const Lamp& b) { return a.away < b.away; });
    struct Turn { size_t slot; bool fresh; float away; };
    std::vector<Turn> turns, stirring;
    std::vector<std::pair<size_t, Lamp*>> given;
    size_t have = 0;
    std::vector<Lamp*> without;
    // Those that have a map keep it.
    for (Lamp& lamp : lamps) {
        lamp.map = 0;
        if (lamp.torch) {
            if (options.torch) lamp.map = -1, now_.push_back({lamp.beam, -1}); // (it moves all the time)
            continue;
        }
        if (!options.lamps || have == kLayers) continue;
        have++;
        const auto it = std::find_if(slots_.begin(), slots_.end(), [&](const Slot& s) { return s.used && s.id == lamp.id; });
        if (it == slots_.end()) without.push_back(&lamp);
        else it->since = frame_, given.push_back({size_t(it - slots_.begin()), &lamp});
    }
    for (Lamp* const lamp : without) { // the one unused the longest
        const auto it = std::min_element(slots_.begin(), slots_.end(), [](const Slot& a, const Slot& b) { return a.since < b.since; });
        *it = {lamp->id, lamp->beam, true, false, true, frame_};
        given.push_back({size_t(it - slots_.begin()), lamp});
    }
    for (const auto& [slot, lamp] : given) {
        Slot& s = slots_[slot];
        if (!s.beam.same(lamp->beam)) s.beam = lamp->beam, s.stale = true;
        if (!s.stale && !s.stirred) s.stirred = std::any_of(stirred.begin(), stirred.end(), [&](const auto& b) { return s.beam.touches({b[0], b[1], b[2]}, b[3]); });
        // (One out of sight waits for those in sight, however near.)
        if (s.stale || s.stirred) (s.stale || !options.by_turns || all ? turns : stirring).push_back({slot, !s.drawn, lamp->away + (lamp->seen ? 0.0f : 1000.0f)});
    }
    if (!stirring.empty()) { // those that have waited the longest, none two frames in a row
        const size_t half = (stirring.size() + 1) / 2;
        std::erase_if(stirring, [&](const Turn& t) { return frame_ - slots_[t.slot].drawn_at < 2; });
        std::stable_sort(stirring.begin(), stirring.end(), [&](const Turn& a, const Turn& b) { return slots_[a.slot].drawn_at < slots_[b.slot].drawn_at; });
        if (stirring.size() > half) stirring.resize(half);
        turns.insert(turns.end(), stirring.begin(), stirring.end());
    }
    std::sort(turns.begin(), turns.end(), [](const Turn& a, const Turn& b) { return a.fresh != b.fresh ? a.fresh : a.away < b.away; });
    if (!all && turns.size() > size_t(options.most)) turns.resize(size_t(options.most));
    for (const Turn& t : turns) {
        Slot& s = slots_[t.slot];
        s.drawn = true, s.stale = s.stirred = false, s.drawn_at = frame_;
        now_.push_back({s.beam, int(t.slot)});
    }
    for (const auto& [slot, lamp] : given) if (slots_[slot].drawn) lamp->map = int(slot) + 1;
    return now_;
}

} // namespace iso
