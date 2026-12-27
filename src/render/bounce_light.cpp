#include "render/bounce_light.h"
#include "render/gpu_turn.h"

#include "render/shaders/spirv/bounce_clusters_comp.h"
#include "render/shaders/spirv/bounce_patches_comp.h"
#include "render/shaders/spirv/bounce_texels_comp.h"
#include "render/shaders/spirv/bounce_things_comp.h"

#include <cstdio>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <stdexcept>

namespace iso {
namespace {

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string("light that goes round: ") + what + ": " + SDL_GetError()); }

Uint32 bytes4(float x, float y, float z, bool sign) {
    auto one = [&](float v) { return Uint32(Uint8(std::lround(std::clamp(v, sign ? -1.0f : 0.0f, 1.0f) * (sign ? 127 : 255)))); };
    return one(x) | one(y) << 8 | one(z) << 16;
}

struct Patch { float at[3]; Uint32 texel, normal, color, glow = ~0u, spare = 0; }; // the shaders'
struct Placed { float at[3]; Uint32 more; };                          // their Cluster and Texel

} // namespace

std::array<float, 4> BounceLight::place(const Bounce::Place& of) {
    if (of.slice < 0 || of.slice >= kAcross * kAcross) return {0, 0, -1, -1};
    const float x = float(of.slice % kAcross * BounceSlice::kSide), y = float(of.slice / kAcross * BounceSlice::kSide);
    return {of.scale[0] / kSide, of.scale[1] / kHigh, (of.offset[0] + x) / kSide, (of.offset[1] + y) / kHigh};
}

static uint64_t cell_of(int x, int y, int z) { return uint64_t(uint32_t(x) & 0xFFFFF) | uint64_t(uint32_t(y) & 0xFFFFF) << 20 | uint64_t(uint32_t(z) & 0xFFFFF) << 40; }

// The receivers in the open about a point, of one slice, each by how near it is (the game: the 8 corners of the cell of them it is in).
bool BounceLight::probes_around(gr::Vec3 at, float share, Around& out) const {
    std::vector<std::pair<float, const Probe*>> found;
    const int x = int(std::floor(at.x / kApart)), y = int(std::floor(at.y / kApart)), z = int(std::floor(at.z / kApart));
    for (int k = z - 1; k <= z + 1; k++) for (int j = y - 1; j <= y + 1; j++) for (int i = x - 1; i <= x + 1; i++)
        if (const auto it = probes_.find(cell_of(i, j, k)); it != probes_.end()) for (const Probe& p : it->second) {
            const float part = std::max(1 - std::abs(at.x - p.at.x) / kApart, 0.0f) * std::max(1 - std::abs(at.y - p.at.y) / kApart, 0.0f) * std::max(1 - std::abs(at.z - p.at.z) / kApart, 0.0f);
            if (part > 0.001f) found.push_back({part, &p});
        }
    if (found.empty()) return false;
    std::unordered_map<int, float> of; // (two slices' may lie among each other, one of them behind a wall)
    for (const auto& [part, p] : found) of[p->slice] += part;
    const int slice = std::max_element(of.begin(), of.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    std::erase_if(found, [&](const auto& f) { return f.second->slice != slice; });
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    if (found.size() > out.size()) found.resize(out.size());
    float whole = 0;
    for (const auto& [part, p] : found) whole += part;
    out = {};
    for (size_t i = 0; i < found.size(); i++) out[i] = found[i].second->texel | Uint32(std::lround(found[i].first / whole * share * 16383)) << 18;
    return true;
}

BounceLight::Around BounceLight::look_around(gr::Vec3 at, float share) const {
    if (!somewhere(at)) return {};
    if (Around probes; probes_around(at, share, probes)) return probes;
    std::vector<std::pair<float, Uint32>> found;
    const int x = int(std::floor(at.x / kNear)), y = int(std::floor(at.y / kNear)), z = int(std::floor(at.z / kNear));
    for (int reach = 1; reach <= 3 && found.empty(); reach += 2) { // (farther only where there is nothing near)
        const float most = kNear * float(reach);
        for (int k = z - reach; k <= z + reach; k++) for (int j = y - reach; j <= y + reach; j++) for (int i = x - reach; i <= x + reach; i++)
            if (const auto it = near_.find(cell_of(i, j, k)); it != near_.end()) for (const Near& n : it->second) {
                const gr::Vec3 off = at - n.at;
                const float d2 = gr::dot(off, off), part = 1 - d2 / (most * most);
                if (part > 0 && gr::dot(off, n.normal) > -0.1f) found.push_back({part * part / (d2 + 0.3f), n.texel}); // (not the wall's other side)
            }
    }
    Around out{};
    const size_t count = std::min(found.size(), out.size());
    std::partial_sort(found.begin(), found.begin() + std::ptrdiff_t(count), found.end(), std::greater<>());
    float whole = 0;
    for (size_t i = 0; i < count; i++) whole += found[i].first;
    for (size_t i = 0; i < count; i++) out[i] = found[i].second | Uint32(std::lround(found[i].first / whole * share * 16383)) << 18;
    return out;
}

static std::array<float, 4> spot_of(Uint32 thing) {
    constexpr Uint32 kSide = BounceLight::kSide;
    return {0, 0, (float(thing % kSide) + 0.5f) / kSide, (float(thing / kSide + kSide) + 0.5f) / BounceLight::kHigh};
}

std::array<float, 4> BounceLight::thing(gr::Vec3 at) {
    if (still_.size() >= kThings - kMoving) return {0, 0, -1, -1};
    still_.push_back(look_around(at));
    return spot_of(kMoving + Uint32(still_.size()) - 1);
}

std::array<float, 4> BounceLight::follow(uint64_t name, gr::Vec3 at, bool passing, float share) {
    auto it = followers_.find(name);
    const bool fresh = it == followers_.end();
    if (fresh) {
        if (free_.empty() && moving_.size() >= kMoving) return {0, 0, -1, -1};
        if (free_.empty()) free_.push_back(Uint32(moving_.size())), moving_.emplace_back();
        it = followers_.emplace(name, Follower{free_.back(), at, passing, true}).first;
        free_.pop_back();
    }
    Follower& f = it->second;
    f.seen = true;
    if (static int said = 0; !somewhere(at) && said < 8) said++, std::printf("bounce: what moves as %llu (%s) is nowhere: %g %g %g\n", static_cast<unsigned long long>(name >> 1), name & 1 ? "a placement" : "a character", double(at.x), double(at.y), double(at.z));
    if (fresh || gr::length(at - f.at) > 0.03f) f.at = at, moving_[f.slot] = look_around(at, share), moved_ = true;
    return spot_of(f.slot);
}

void BounceLight::forget() {
    for (auto it = followers_.begin(); it != followers_.end();) {
        if (it->second.passing && !it->second.seen) free_.push_back(it->second.slot), it = followers_.erase(it);
        else it->second.seen = false, ++it;
    }
}

// A patch's color as the game's shader takes it: a tenth of the way to the same as bright as it can be (gRadiosityAlbedoOverbrightAmount).
static Uint32 brighter(std::array<float, 3> c) {
    const float most = std::max({c[0], c[1], c[2]}) + 1e-4f;
    for (float& v : c) v += 0.1f * ((v + 1e-4f) / most - v);
    return bytes4(c[0], c[1], c[2], false);
}

BounceLight::BounceLight(gr::GpuContext& gpu, const Bounce& bounce) : gpu_(gpu) {
    std::vector<Patch> patches;
    std::vector<Placed> clusters, texels;
    std::vector<Uint32> members, seen, bases;
    for (size_t n = 0; n < std::min<size_t>(bounce.slices.size(), kAcross * kAcross); n++) {
        const BounceSlice& s = bounce.slices[n];
        const Uint32 left = Uint32(n % kAcross) * BounceSlice::kSide, top = Uint32(n / kAcross) * BounceSlice::kSide;
        auto spot = [&](uint32_t texel) { return (left + texel % BounceSlice::kSide) | (top + texel / BounceSlice::kSide) << 16; };
        // (Only those there are: most lists are half empty.)
        std::vector<Uint32> patch_at(s.patches.size()), cluster_at(s.clusters.size(), ~0u);
        for (size_t i = 0; i < s.patches.size(); i++) {
            const BounceSlice::Patch& p = s.patches[i];
            patch_at[i] = Uint32(patches.size());
            if (p.size > 0) patches.push_back({{p.at[0], p.at[1], p.at[2]}, p.texel == BounceSlice::kNone ? ~0u : spot(p.texel), bytes4(p.normal[0], p.normal[1], p.normal[2], true), brighter(p.color)});
            else patch_at[i] = ~0u;
            if (p.size > 0 && p.texel != BounceSlice::kNone) {
                const Uint32 texel = (left + p.texel % BounceSlice::kSide) + (top + p.texel / BounceSlice::kSide) * kSide;
                near_[cell_of(int(std::floor(p.at[0] / kNear)), int(std::floor(p.at[1] / kNear)), int(std::floor(p.at[2] / kNear)))].push_back({{p.at[0], p.at[1], p.at[2]}, {p.normal[0], p.normal[1], p.normal[2]}, texel});
            }
        }
        for (const uint16_t t : s.probes) {
            const auto& p = s.receivers[s.receiver_of[t]];
            probes_[cell_of(int(std::floor(p[0] / kApart)), int(std::floor(p[1] / kApart)), int(std::floor(p[2] / kApart)))]
                .push_back({{p[0], p[1], p[2]}, (left + t % BounceSlice::kSide) + (top + t / BounceSlice::kSide) * kSide, int(n)});
        }
        for (const BounceSlice::Glow& g : s.glows) {
            const Uint32 p = patch_at[g.patch];
            if (p == ~0u) continue;
            if (patches[p].glow == ~0u) patches[p].glow = Uint32(given_off_.size()), given_off_.push_back({});
            if (objects_.empty() || objects_.back().placement != g.placement) objects_.push_back({g.placement, {-1, -1, -1}, 0});
            glowing_.push_back({patches[p].glow, Uint32(objects_.size() - 1), g.much, g.strength, g.color});
        }
        const Uint32 base = Uint32(clusters.size());
        for (size_t i = 0; i < s.clusters.size(); i++) {
            const BounceSlice::Cluster& c = s.clusters[i];
            const size_t from = members.size();
            for (uint32_t k = 0; k < c.count && members.size() - from < 1023; k++)
                if (const Uint32 p = patch_at[s.members[c.first + k]]; p != ~0u) members.push_back(p);
            if (members.size() == from) continue;
            cluster_at[i] = Uint32(clusters.size()) - base;
            clusters.push_back({{c.at[0], c.at[1], c.at[2]}, Uint32(from) | Uint32(members.size() - from) << 22});
        }
        for (uint32_t t = 0; t < BounceSlice::kSize; t++) {
            const uint32_t r = s.receiver_of[t];
            if (r == BounceSlice::kNone) continue;
            std::array<Uint32, BounceSlice::kSources> of{};
            for (size_t k = 0; k < of.size(); k++) {
                const Uint32 c = cluster_at[s.sources[r * of.size() + k]];
                if (c != ~0u) of[k] = c | Uint32(std::lround(std::sqrt(std::clamp(s.weights[r * of.size() + k], 0.0f, 1.0f)) * 65535)) << 16;
            }
            std::sort(of.begin(), of.end(), [](Uint32 a, Uint32 b) { return a >> 16 > b >> 16; });
            texels.push_back({{s.receivers[r][0], s.receivers[r][1], s.receivers[r][2]}, spot(t)});
            bases.push_back(base);
            seen.insert(seen.end(), of.begin(), of.end());
        }
    }
    if (patches.empty() || clusters.empty() || texels.empty() || members.size() >= 1u << 22) throw std::runtime_error("light that goes round: a table that is empty or too large");
    counts_[0] = Uint32(patches.size()), counts_[1] = Uint32(clusters.size()), counts_[2] = Uint32(texels.size());

    if (given_off_.empty()) given_off_.push_back({});
    gr::Uploader up(gpu.device());
    auto buffer = [&](const auto& of) { return up.buffer(SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, of.data(), Uint32(of.size() * sizeof of[0])); };
    patches_ = buffer(patches), clusters_ = buffer(clusters), members_ = buffer(members), texels_ = buffer(texels), seen_ = buffer(seen), bases_ = buffer(bases), glows_ = buffer(given_off_);
    { const GpuTurn turn; if (!up.submit()) fail("upload"); }
    const SDL_GPUBufferCreateInfo ai{SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, kThings * sizeof(Around), 0};
    const SDL_GPUTransferBufferCreateInfo as{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, ai.size, 0};
    around_ = SDL_CreateGPUBuffer(gpu.device(), &ai), around_staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &as);
    auto worked = [&](Uint32 count) {
        const SDL_GPUBufferCreateInfo info{SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, count * 8, 0};
        return SDL_CreateGPUBuffer(gpu.device(), &info);
    };
    given_ = worked(counts_[0]), sources_ = worked(counts_[1]), reached_ = worked(kSide * kSide * 2);
    if (!around_ || !around_staging_ || !reached_) fail("buffers");
    const SDL_GPUTransferBufferCreateInfo gi{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, Uint32(given_off_.size() * 16), 0};
    glow_staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &gi);
    if (!glows_ || !glow_staging_ || !patches_ || !clusters_ || !members_ || !texels_ || !seen_ || !bases_ || !given_ || !sources_) fail("buffers");

    auto picture = [&](SDL_GPUTextureFormat format) {
        const GpuTurn turn;
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
        info.width = kSide, info.height = kHigh;
        info.layer_count_or_depth = info.num_levels = 1;
        return SDL_CreateGPUTexture(gpu.device(), &info);
    };
    light_ = picture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT), way_ = picture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_SNORM);
    // (Black where there is no texel: a filtered read may touch one.)
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, kSide * kHigh * 8, 0};
    SDL_GPUTransferBuffer* const staging = SDL_CreateGPUTransferBuffer(gpu.device(), &ti);
    void* const to = staging ? SDL_MapGPUTransferBuffer(gpu.device(), staging, false) : nullptr;
    std::optional<GpuTurn> turn(std::in_place);
    SDL_GPUCommandBuffer* const cmd = to && light_ && way_ ? SDL_AcquireGPUCommandBuffer(gpu.device()) : nullptr;
    if (!cmd) fail("pictures");
    std::memset(to, 0, ti.size);
    SDL_UnmapGPUTransferBuffer(gpu.device(), staging);
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    for (SDL_GPUTexture* t : {light_, way_}) {
        const SDL_GPUTextureTransferInfo from{staging, 0, kSide, kHigh};
        const SDL_GPUTextureRegion region{t, 0, 0, 0, 0, 0, kSide, kHigh, 1};
        SDL_UploadToGPUTexture(copy, &from, &region, false);
    }
    SDL_EndGPUCopyPass(copy);
    if (!SDL_SubmitGPUCommandBuffer(cmd)) fail("pictures");
    turn.reset();
    SDL_ReleaseGPUTransferBuffer(gpu.device(), staging);

    auto step = [&](const unsigned char* code, size_t size, Uint32 samplers, Uint32 read, Uint32 images, Uint32 written) {
        SDL_GPUComputePipelineCreateInfo info{};
        info.code = code, info.code_size = size, info.entrypoint = "main", info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.num_samplers = samplers, info.num_readonly_storage_buffers = read, info.num_readwrite_storage_textures = images, info.num_readwrite_storage_buffers = written;
        info.num_uniform_buffers = 1;
        info.threadcount_x = 64, info.threadcount_y = info.threadcount_z = 1;
        SDL_GPUComputePipeline* const p = SDL_CreateGPUComputePipeline(gpu.device(), &info);
        if (!p) fail("a step");
        return p;
    };
    steps_[0] = step(shaders::bounce_patches_comp_spv, sizeof shaders::bounce_patches_comp_spv, 1, 5, 0, 1);
    steps_[1] = step(shaders::bounce_clusters_comp_spv, sizeof shaders::bounce_clusters_comp_spv, 0, 3, 0, 1);
    steps_[2] = step(shaders::bounce_texels_comp_spv, sizeof shaders::bounce_texels_comp_spv, 0, 5, 2, 1);
    steps_[3] = step(shaders::bounce_things_comp_spv, sizeof shaders::bounce_things_comp_spv, 0, 2, 2, 0);
}

BounceLight::~BounceLight() {
    SDL_GPUDevice* const d = gpu_.device();
    for (auto* p : steps_) if (p) SDL_ReleaseGPUComputePipeline(d, p);
    for (auto* b : {patches_, given_, clusters_, members_, sources_, texels_, seen_, bases_, glows_, around_, reached_}) if (b) SDL_ReleaseGPUBuffer(d, b);
    if (around_staging_) SDL_ReleaseGPUTransferBuffer(d, around_staging_);
    if (glow_staging_) SDL_ReleaseGPUTransferBuffer(d, glow_staging_);
    for (auto* t : {light_, way_}) if (t) SDL_ReleaseGPUTexture(d, t);
}

void BounceLight::run(SDL_GPUCommandBuffer* cmd, const Lights& lights, int part, int parts, bool fresh) {
    struct { float grid[4]; Sint32 size[4]; Uint32 first, count, fresh, spare; } u{};
    std::copy_n(lights.grid, 4, u.grid);
    std::copy_n(lights.size, 4, u.size);
    u.fresh = fresh;
    // (The lists go slice by slice, so one part's patches are mostly what its own texels see.)
    for (size_t k = 0; k < 5; k++) { // (the things twice: a part of those that stay, all that move)
        const Uint32 all = k < 3 ? counts_[k] : k == 3 ? Uint32(still_.size()) : Uint32(moving_.size());
        u.first = Uint32(Uint64(all) * Uint32(part) / Uint32(parts));
        u.count = Uint32(Uint64(all) * Uint32(part + 1) / Uint32(parts)) - u.first;
        if (k == 3) u.first += kMoving;
        if (k == 4) u.first = 0, u.count = all;
        if (!u.count) continue;
        SDL_GPUStorageBufferReadWriteBinding out{};
        out.buffer = k == 0 ? given_ : k == 1 ? sources_ : reached_;
        SDL_GPUStorageTextureReadWriteBinding pictures[2]{};
        pictures[0].texture = light_, pictures[1].texture = way_;
        SDL_GPUComputePass* const pass = SDL_BeginGPUComputePass(cmd, pictures, k >= 2 ? 2 : 0, &out, k > 2 ? 0 : 1);
        SDL_BindGPUComputePipeline(pass, steps_[std::min<size_t>(k, 3)]);
        if (k == 0) {
            const SDL_GPUTextureSamplerBinding seen[1] = {{light_, gpu_.sampler(true, true, true)}};
            SDL_BindGPUComputeSamplers(pass, 0, seen, 1);
            SDL_GPUBuffer* const read[5] = {lights.records, lights.cells, lights.lists, patches_, glows_};
            SDL_BindGPUComputeStorageBuffers(pass, 0, read, 5);
        } else if (k == 1) {
            SDL_GPUBuffer* const read[3] = {clusters_, members_, given_};
            SDL_BindGPUComputeStorageBuffers(pass, 0, read, 3);
        } else if (k > 2) {
            SDL_GPUBuffer* const read[2] = {around_, reached_};
            SDL_BindGPUComputeStorageBuffers(pass, 0, read, 2);
        } else {
            SDL_GPUBuffer* const read[5] = {texels_, seen_, clusters_, sources_, bases_};
            SDL_BindGPUComputeStorageBuffers(pass, 0, read, 5);
        }
        SDL_PushGPUComputeUniformData(cmd, 0, &u, sizeof u);
        SDL_DispatchGPUCompute(pass, (u.count + 63) / 64, 1, 1);
        SDL_EndGPUComputePass(pass);
    }
}

void BounceLight::send_glows(SDL_GPUCommandBuffer* cmd) {
    constexpr float kStrength = 8; // the game's gRadiosityEmissiveSurfaceScale
    std::fill(given_off_.begin(), given_off_.end(), std::array<float, 4>{});
    for (const Glow& g : glowing_) {
        const Object& o = objects_[g.object];
        const float much = g.much * (o.flags & Emits::Absolute ? 1 : g.strength) * kStrength;
        for (size_t k = 0; k < 3; k++) given_off_[g.patch][k] += o.tint[k] * much * (o.flags & Emits::Recolored ? 1 : g.color[k]);
    }
    void* const to = SDL_MapGPUTransferBuffer(gpu_.device(), glow_staging_, true);
    if (!to) return;
    std::memcpy(to, given_off_.data(), given_off_.size() * 16);
    SDL_UnmapGPUTransferBuffer(gpu_.device(), glow_staging_);
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTransferBufferLocation from{glow_staging_, 0};
    const SDL_GPUBufferRegion region{glows_, 0, Uint32(given_off_.size() * 16)};
    SDL_UploadToGPUBuffer(copy, &from, &region, true);
    SDL_EndGPUCopyPass(copy);
}

void BounceLight::send_things(SDL_GPUCommandBuffer* cmd) {
    if (!moved_ && sent_ == still_.size()) return;
    auto* const to = static_cast<Uint8*>(SDL_MapGPUTransferBuffer(gpu_.device(), around_staging_, true));
    if (!to) return;
    const Uint32 moving = Uint32(moving_.size() * sizeof(Around)), still = Uint32((still_.size() - sent_) * sizeof(Around));
    std::memcpy(to, moving_.data(), moving);
    std::memcpy(to + moving, still_.data() + sent_, still);
    SDL_UnmapGPUTransferBuffer(gpu_.device(), around_staging_);
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTransferBufferLocation from{around_staging_, 0}, more{around_staging_, moving};
    const SDL_GPUBufferRegion region{around_, 0, moving}, beyond{around_, Uint32((kMoving + sent_) * sizeof(Around)), still};
    if (moving) SDL_UploadToGPUBuffer(copy, &from, &region, false);
    if (still) SDL_UploadToGPUBuffer(copy, &more, &beyond, false);
    SDL_EndGPUCopyPass(copy);
    sent_ = still_.size(), moved_ = false;
}

void BounceLight::update(SDL_GPUCommandBuffer* cmd, const Lights& lights, int parts) {
    send_things(cmd);
    for (int k = 0; fresh_ && k < 4; k++) run(cmd, lights, 0, 1, k == 0);
    fresh_ = false;
    next_ %= parts;
    run(cmd, lights, next_++, parts, false);
}

std::string BounceLight::summary() const {
    return "light goes round " + std::to_string(counts_[0]) + " patches, " + std::to_string(counts_[1]) + " clusters, " + std::to_string(counts_[2]) + " texels, " + std::to_string(objects_.size()) + " things that glow, " + std::to_string(still_.size()) + " in no lightmap";
}

} // namespace iso
