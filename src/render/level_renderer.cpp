#include "render/level_renderer.h"

#include "render/shaders/spirv/level_frag.h"
#include "render/shaders/spirv/level_frag_cutout.h"
#include "render/shaders/spirv/level_frag_cutout_multiview.h"
#include "render/shaders/spirv/level_frag_multiview.h"
#include "render/shaders/spirv/level_vert.h"
#include "render/shaders/spirv/level_vert_multiview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <thread>

namespace iso {
namespace {

struct Vertex { float position[3]; int8_t normal[4], tangent[4]; float uv[2]; uint8_t color[4]; };
static_assert(sizeof(Vertex) == 32);
enum Flag : Uint32 { Normal = 1, Dielectric = 2, MetalMask = 4, Emissive = 8, AlphaMap = 16, AlphaRed = 32, Glass = 64, VertexColor = 128, Gray = 256, IsBlended = 512 }; // level.frag's

int8_t packed(float x) { return int8_t(std::lround(std::clamp(x, -1.0f, 1.0f) * 127)); }

// (Not sRGB ones: the game's shaders take a picture's texels as they are and square them.)
SDL_GPUTextureFormat block_format(const Texture& t) {
    switch (t.format) {
    case TextureFormat::Bc1: return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM;
    case TextureFormat::Bc2: return SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM;
    case TextureFormat::Bc3: return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
    case TextureFormat::Bc5: return SDL_GPU_TEXTUREFORMAT_BC5_RG_UNORM;
    case TextureFormat::Bc7: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
    default: return SDL_GPU_TEXTUREFORMAT_INVALID;
    }
}

// A surface's tints and where its pictures start, from its placement's constants.
template <typename I> void set_constants(I& instance, const uint8_t* from) {
    std::memcpy(instance.vertex_scale, from, 16);
    std::memcpy(instance.diffuse_scale, from + 16, 16);
    float more[2]; // an offset before the scale
    std::memcpy(instance.atlas, from + 48, 16);
    std::memcpy(more, from + 72, 8);
    for (int k = 0; k < 2; k++) instance.atlas[k] += more[k] * instance.atlas[2 + k];
}

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string(what) + ": " + SDL_GetError()); }

} // namespace

SDL_GPUTexture* LevelRenderer::texture(gr::Uploader& up, const TexturePack& pack, const Texture& t) {
    if (t.state & (2 | 16)) return nullptr; // cubes and volumes: not surfaces' own pictures
    SDL_GPUTexture* made = nullptr;
    if (const SDL_GPUTextureFormat format = block_format(t); format != SDL_GPU_TEXTUREFORMAT_INVALID && SDL_GPUTextureSupportsFormat(gpu_.device(), format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        blocks_++;
        const Image& top = t.best();
        // The streamed picture's smaller mips are the small picture's.
        const bool both = t.large.length && t.small.length && t.small.width == std::max(1, t.large.width >> t.large.mips) &&
                          t.small.height == std::max(1, t.large.height >> t.large.mips);
        Bytes data(top.length + (both ? t.small.length : 0));
        std::ifstream file(pack.pak, std::ios::binary);
        file.seekg(std::streamoff(top.offset));
        file.read(reinterpret_cast<char*>(data.data()), std::streamsize(top.length));
        if (both) {
            file.seekg(std::streamoff(t.small.offset));
            file.read(reinterpret_cast<char*>(data.data() + top.length), std::streamsize(t.small.length));
        }
        if (!file) throw std::runtime_error("cannot read " + pack.pak.string());
        made = up.texture_blocks(format, top.width, top.height, Uint32(top.mips + (both ? t.small.mips : 0)), data.data(), data.size());
    } else if (const Pixels px = decode_top(pack, t); !px.rgba.empty()) {
        std::vector<Uint32> texels(px.rgba.size() / 4);
        std::memcpy(texels.data(), px.rgba.data(), px.rgba.size());
        made = up.texture_rgba(px.width, px.height, texels.data(), true);
    }
    // (else: a device without these blocks, or a format that is none, unpacked)
    if (made) textures_.push_back(made);
    return made;
}

LevelRenderer::LevelRenderer(gr::GpuContext& gpu, const std::filesystem::path& folder, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated, bool live)
    : gpu_(gpu), live_(live) {
    // The textures all levels share: env/global, beside env/production (the add-ons' levels are a folder deeper).
    std::filesystem::path global;
    for (std::filesystem::path up = std::filesystem::absolute(folder); up.has_relative_path() && global.empty(); up = up.parent_path())
        if (std::filesystem::exists(up / "global/world/global_textures_headers.all.bin")) global = up / "global/world";
    if (global.empty()) throw std::runtime_error("no global/world above " + folder.string());
    const Level level = load_level(folder);
    const Materials mats = load_materials(folder);
    const TexturePack own = load_textures(folder / "renderable/level_texture_headers.all.bin", folder / "renderable/level_textures.all.pak");
    const TexturePack shared = load_textures(global / "global_textures_headers.all.bin", global / "global_textures.all.pak");

    // What is drawn, by material and mesh.
    struct Placed { int material, model, group; float from, to; const Placement* place; };
    for (const Placement& p : level.placements) {
        Place at{p.first, p.count, {}, 0, !live, {}, {}};
        for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) at.rows[a * 4 + k] = p.transform[k * 4 + a];
        if (live) places_by_first_.emplace(p.first, int(places_.size()));
        places_.push_back(at);
    }
    std::vector<Placed> placed;
    std::vector<char> needed(level.submeshes.size());
    auto place = [&](const Placement& p, const Renderable& r, int group, float from, float to) {
        if (r.model_source != 0 || r.model < 0 || r.material < 0 || level.submeshes[size_t(r.model)].data.empty()) return false;
        if (mats.shaders[size_t(mats.materials[size_t(r.material)].shader)].family != 17) return false; // environment surfaces
        placed.push_back({r.material, r.model, group, from, to, &p});
        needed[size_t(r.model)] = 1;
        return true;
    };
    auto submesh = [&](const Renderable& r) { return r.model_source == 0 && r.model >= 0 ? &level.submeshes[size_t(r.model)] : nullptr; };
    for (const Placement& p : level.placements) {
        if ((p.cull & 4) && !live) continue; // not rendered
        for (int k = 0; k < p.count; k++) {
            const Renderable& r = level.renderables[size_t(p.first + k)];
            const Submesh* s = submesh(r);
            if (!r.lod_count || !s) { place(p, r, -1, 0, 0); continue; }
            // The first part of a model with LODs, the nearest LOD's others after it; its list has the other LODs' parts
            // one LOD after another. A LOD's first part has its range, and each leads to the next until the last.
            const int group = int(groups_.size());
            const auto& t = p.transform;
            const float x = (s->min[0] + s->max[0]) / 2, y = (s->min[1] + s->max[1]) / 2, z = (s->min[2] + s->max[2]) / 2;
            groups_.push_back({t[0] * x + t[4] * y + t[8] * z + t[12], t[1] * x + t[5] * y + t[9] * z + t[13], t[2] * x + t[6] * y + t[10] * z + t[14]});
            group_middles_.push_back({x, y, z});
            places_[size_t(&p - level.placements.data())].groups.push_back(group);
            const size_t first = placed.size();
            float from = 0, to = s->lod_max, reached = 0;
            place(p, r, group, from, to);
            for (; s->next_model >= 0 && k + 1 < p.count && level.renderables[size_t(p.first + k + 1)].model == s->next_model; k++) {
                const Renderable& next = level.renderables[size_t(p.first + k + 1)];
                place(p, next, group, from, to);
                s = submesh(next);
            }
            if (placed.size() > first) reached = to;
            bool starts = true;
            for (int q = 0; q < r.lod_count; q++) {
                const Renderable& l = level.renderables[size_t(r.lod_first + q)];
                const Submesh* ls = submesh(l);
                if (!ls) continue;
                if (starts) from = ls->lod_min, to = ls->lod_max;
                starts = ls->next_model < 0;
                if (ls->flags & (1u << 5 | 1u << 6)) continue; // for bullets, for shadows
                if (place(p, l, group, from, to)) reached = std::max(reached, to);
            }
            for (size_t i = first; i < placed.size(); i++) if (placed[i].to >= reached) placed[i].to = 1e9f; // (the last one there is stays)
        }
    }
    std::stable_sort(placed.begin(), placed.end(), [](const Placed& a, const Placed& b) { return std::pair(a.material, a.model) < std::pair(b.material, b.model); });
    occluders_ = Occluders(load_occluders(folder));

    std::vector<Mesh> meshes(level.submeshes.size());
    std::vector<std::thread> threads;
    for (size_t w = 0; w < 4; w++)
        threads.emplace_back([&, w] {
            for (size_t i = w; i < meshes.size(); i += 4)
                if (needed[i]) meshes[i] = decode(level.submeshes[i], level.formats[level.submeshes[i].format]);
        });
    for (auto& t : threads) t.join();

    std::vector<Vertex> vertices;
    std::vector<Uint32> indices;
    geometry_.resize(meshes.size());
    for (size_t i = 0; i < meshes.size(); i++) {
        const Mesh& m = meshes[i];
        if (m.positions.empty() || m.uvs.size() != m.positions.size() || m.normals.size() != m.positions.size()) continue;
        if (!m.indices.empty() && *std::max_element(m.indices.begin(), m.indices.end()) >= m.positions.size()) continue;
        Geometry& g = geometry_[i];
        g.first_index = Uint32(indices.size());
        g.index_count = Uint32(m.indices.size());
        g.vertex = Sint32(vertices.size());
        gr::Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        for (size_t v = 0; v < m.positions.size(); v++) {
            const auto& p = m.positions[v];
            const gr::Vec3 n{m.normals[v][0], m.normals[v][1], m.normals[v][2]};
            gr::Vec3 t{1, 0, 0};
            const float side = m.sides[v] < 0 ? -1.0f : 1.0f;
            std::array<float, 4> c{1, 1, 1, 1};
            if (m.colors.size() == m.positions.size()) c = m.colors[v];
            auto byte = [](float x) { return uint8_t(std::lround(std::clamp(x, 0.0f, 1.0f) * 255)); };
            if (m.tangents.size() == m.positions.size()) t = gr::normalize({m.tangents[v][0], m.tangents[v][1], m.tangents[v][2]});
            vertices.push_back({{p[0], p[1], p[2]}, {packed(n.x), packed(n.y), packed(n.z), 0}, {packed(t.x), packed(t.y), packed(t.z), packed(side)}, {m.uvs[v][0], m.uvs[v][1]}, {byte(c[0]), byte(c[1]), byte(c[2]), byte(c[3])}});
            low = {std::min(low.x, p[0]), std::min(low.y, p[1]), std::min(low.z, p[2])};
            high = {std::max(high.x, p[0]), std::max(high.y, p[1]), std::max(high.z, p[2])};
        }
        indices.insert(indices.end(), m.indices.begin(), m.indices.end());
        g.center = (low + high) * 0.5f;
        g.half = (high - low) * 0.5f;
        g.radius = gr::length(g.half);
        g.ready = true;
    }

    gr::Uploader up(gpu.device());
    vertices_ = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, vertices.data(), Uint32(vertices.size() * sizeof(Vertex)));
    indices_ = up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, indices.data(), Uint32(indices.size() * 4));
    const Uint32 flat = 0xFFFF8080u;
    flat_ = up.texture_rgba(1, 1, &flat, false);

    std::map<int, int> surface_of;
    std::map<std::pair<int, int>, SDL_GPUTexture*> held;
    auto surface = [&](int material) {
        const auto [found, fresh] = surface_of.try_emplace(material, int(surfaces_.size()));
        if (!fresh) return found->second;
        const size_t m = size_t(material);
        const uint64_t features = mats.shaders[size_t(mats.materials[m].shader)].features;
        auto number = [&](size_t parameter, float otherwise) { const float* p = mats.parameter(m, parameter, 1); return p ? *p : otherwise; };
        auto rgb = [&](size_t parameter, float* out, float otherwise) { const float* p = mats.parameter(m, parameter, 3); for (int k = 0; k < 3; k++) out[k] = p ? p[k] : otherwise; };
        auto picture = [&](size_t slot) -> SDL_GPUTexture* {
            const TextureRef* r = mats.texture(m, slot);
            if (!r) return nullptr;
            const auto [it, first] = held.try_emplace({r->source, r->index}, nullptr);
            if (first) {
                const TexturePack& pack = r->source ? shared : own;
                it->second = texture(up, pack, pack.textures[size_t(r->index)]);
                if (up.staged() > (size_t(64) << 20)) up.submit();
            }
            return it->second;
        };
        Surface s{};
        // docs/RENDERER.md has what each parameter and feature does.
        auto feature = [&](int bit) { return (features >> bit & 1) != 0; };
        SDL_GPUTexture *diffuse = picture(1), *normal = feature(18) ? picture(3) : nullptr, *specular = feature(22) ? picture(5) : nullptr;
        SDL_GPUTexture* alpha = feature(12) ? picture(0) : nullptr;
        rgb(7, s.tint, 1); s.tint[3] = number(6, 1);
        s.shine[0] = number(14, 0.17f); s.shine[1] = number(15, 1); s.shine[2] = number(16, 0.5f); s.shine[3] = number(3, 1);
        s.numbers[0] = number(10, 1); s.numbers[1] = number(5, 1); s.numbers[2] = number(38, 1);
        if (const float* t = mats.parameter(m, 7, 4)) s.numbers[2] *= t[3]; s.numbers[3] = number(21, 1);
        s.two_sided = feature(3);
        rgb(22, s.glass, 1); s.glass[3] = number(20, 1);
        s.kind = feature(4) || feature(6) || feature(43) ? Blended : feature(7) ? Cutout : Solid;
        Uint32 flags = 0;
        if (normal) flags |= Normal;
        if (feature(2) || !feature(22)) flags |= Dielectric;
        if (feature(47)) flags |= MetalMask;
        if (alpha) flags |= AlphaMap;
        if (feature(13)) flags |= AlphaRed; // (CathodeLib calls it the green channel; the shaders read red)
        if (feature(27)) flags |= Glass;
        if (feature(0) && !feature(48) && s.kind != Blended) flags |= VertexColor; // (elsewhere it weighs layers)
        if (s.kind == Blended) flags |= IsBlended;
        if (feature(35)) {
            flags |= Emissive;
            rgb(30, s.emission, 1);
            if (s.emission[0] < 0 || s.emission[1] < 0 || s.emission[2] < 0) { // colors the picture's brightness
                flags |= Gray;
                for (int k = 0; k < 3; k++) s.tint[k] = std::abs(s.emission[k]), s.emission[k] = 1;
            }
            // The tint's fourth: a share of the strength, or (negative) in its place.
            const float* t = mats.parameter(m, 30, 4);
            const float strength = !t ? number(29, 1) : t[3] < 0 ? -t[3] : number(29, 1) * t[3];
            for (int k = 0; k < 3; k++) s.emission[k] *= strength;
        }
        s.flags[0] = flags;
        s.textures[0] = diffuse ? diffuse : gpu.white_texture();
        s.textures[1] = normal ? normal : flat_;
        s.textures[2] = specular ? specular : gpu.white_texture();
        s.textures[3] = alpha ? alpha : gpu.white_texture();
        surfaces_.push_back(s);
        return found->second;
    };

    std::vector<float> spread[3];
    std::map<std::array<int, 3>, int> cell_at;
    for (const Placed& p : placed) {
        const Geometry& g = geometry_[size_t(p.model)];
        if (!g.ready) continue;
        const auto& t = p.place->transform;
        Part part;
        for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) part.instance.rows[a * 4 + k] = t[k * 4 + a];
        set_constants(part.instance, p.place->constants.data());
        part.geometry = p.model; part.place = int(p.place - level.placements.data());
        put(part);
        part.group = p.group; part.from = p.from; part.to = p.to;
        part.cell = -1;
        if (constexpr float kCell = 4; part.radius < kCell && !live) {
            const std::array<int, 3> at{int(std::floor(part.center.x / kCell)), int(std::floor(part.center.y / kCell)), int(std::floor(part.center.z / kCell))};
            const auto [it, fresh] = cell_at.try_emplace(at, int(part_cells_.size()));
            if (fresh) part_cells_.emplace_back();
            part.cell = it->second;
            Cell& c = part_cells_[size_t(part.cell)];
            const gr::Vec3 e{std::abs(part.half[0].x) + std::abs(part.half[1].x) + std::abs(part.half[2].x), std::abs(part.half[0].y) + std::abs(part.half[1].y) + std::abs(part.half[2].y),
                             std::abs(part.half[0].z) + std::abs(part.half[1].z) + std::abs(part.half[2].z)};
            c.low = {std::min(c.low.x, part.center.x - e.x), std::min(c.low.y, part.center.y - e.y), std::min(c.low.z, part.center.z - e.z)};
            c.high = {std::max(c.high.x, part.center.x + e.x), std::max(c.high.y, part.center.y + e.y), std::max(c.high.z, part.center.z + e.z)};
        }
        const int s = surface(p.material);
        if (batches_.empty() || batches_.back().geometry != p.model || batches_.back().surface != s) batches_.push_back({p.model, s, parts_.size(), 0});
        batches_.back().count++;
        places_[size_t(part.place)].parts.push_back(int(parts_.size()));
        parts_.push_back(part);
        spread[0].push_back(part.center.x); spread[1].push_back(part.center.y); spread[2].push_back(part.center.z);
    }
    if (parts_.empty()) throw std::runtime_error("a level with nothing to draw");
    if (!up.submit()) fail("upload");

    // The grid covers where the level is, a few far things left out.
    float low[3], high[3];
    for (size_t a = 0; a < 3; a++) {
        std::sort(spread[a].begin(), spread[a].end());
        low[a] = spread[a][spread[a].size() / 200] - 6;
        high[a] = spread[a][spread[a].size() - 1 - spread[a].size() / 200] + 6;
    }
    make_grid(level_lights(level, mats), {low[0], low[1], low[2]}, {high[0], high[1], high[2]});

    const Uint32 bytes = Uint32(parts_.size() * sizeof(Instance));
    const SDL_GPUBufferCreateInfo bi{SDL_GPU_BUFFERUSAGE_VERTEX, bytes, 0};
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0};
    instances_ = SDL_CreateGPUBuffer(gpu.device(), &bi);
    staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &ti);
    if (!vertices_ || !indices_ || !instances_ || !staging_) fail("buffers");
    make_pipelines(color, depth, samples, views, foveated);
    char text[300];
    std::snprintf(text, sizeof text, "%zu parts in %zu batches, %zu surfaces, %zu textures, %.1fM vertices, %.1fM triangles", parts_.size(), batches_.size(), surfaces_.size(),
                  textures_.size(), double(vertices.size()) / 1e6, double(indices.size()) / 3e6);
    summary_ = text + summary_ + "; " + std::to_string(occluders_.size()) + " occluder triangles, " + std::to_string(groups_.size()) + " models with LODs; " + std::to_string(blocks_) + " of " + std::to_string(textures_.size()) + " textures in blocks";
}

void LevelRenderer::put(Part& part) const {
    const Geometry& g = geometry_[size_t(part.geometry)];
    const float* r = part.instance.rows;
    part.center = {r[0] * g.center.x + r[1] * g.center.y + r[2] * g.center.z + r[3], r[4] * g.center.x + r[5] * g.center.y + r[6] * g.center.z + r[7],
                   r[8] * g.center.x + r[9] * g.center.y + r[10] * g.center.z + r[11]};
    const float halves[3] = {g.half.x, g.half.y, g.half.z};
    for (size_t k = 0; k < 3; k++) part.half[k] = gr::Vec3{r[k], r[4 + k], r[8 + k]} * halves[k];
    float most = 0;
    for (size_t k = 0; k < 3; k++) most = std::max(most, std::sqrt(r[k] * r[k] + r[4 + k] * r[4 + k] + r[8 + k] * r[8 + k]));
    part.radius = g.radius * most;
}

void LevelRenderer::follow(const LiveFrame& frame, const LiveObject* changed, const uint64_t* removed) {
    auto leave = [&](uint64_t id) {
        live_lights_.erase(id);
        const auto it = owned_.find(id);
        if (it == owned_.end()) return;
        if (it->second < 0) live_stats_.strangers[-1 - it->second]--;
        else places_[size_t(it->second)].owner = 0, places_[size_t(it->second)].shown = false, live_stats_.followed--;
        owned_.erase(it);
    };
    for (uint32_t i = 0; i < frame.removed; i++) leave(removed[i]);
    for (uint32_t i = 0; i < frame.changed; i++) {
        const LiveObject& o = changed[i];
        if (o.type == 0) { // a light
            std::array<float, 16> t{};
            for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) t[k * 4 + a] = o.rows[a * 4 + k];
            if (o.hidden) live_lights_.erase(o.id);
            else live_lights_[o.id] = make_light(t, o.constants);
            continue;
        }
        if (const auto it = owned_.find(o.id); it != owned_.end() && it->second >= 0 && (places_[size_t(it->second)].first != int(o.first) || places_[size_t(it->second)].count != o.count))
            leave(o.id); // (another in its place)
        auto it = owned_.find(o.id);
        if (it == owned_.end()) { // whose placement it is: the nearest with its parts that is nobody's yet
            int best = -1 - (o.type & 15);
            float nearest = 1e30f;
            const auto [from, to] = places_by_first_.equal_range(int(o.first));
            for (auto k = from; k != to; ++k) {
                const Place& p = places_[size_t(k->second)];
                if (p.owner || p.count != o.count) continue;
                float away = 0;
                for (int a = 0; a < 12; a++) away += (p.rows[a] - o.rows[a]) * (p.rows[a] - o.rows[a]);
                if (away < nearest) nearest = away, best = k->second;
            }
            it = owned_.emplace(o.id, best).first;
            if (best < 0) live_stats_.strangers[-1 - best]++;
            else live_stats_.followed++;
        }
        if (it->second < 0) continue;
        Place& p = places_[size_t(it->second)];
        p.owner = o.id;
        p.shown = !o.hidden;
        const bool moved = std::memcmp(p.rows, o.rows, sizeof p.rows) != 0;
        std::memcpy(p.rows, o.rows, sizeof p.rows);
        for (const int k : p.parts) {
            Part& part = parts_[size_t(k)];
            set_constants(part.instance, o.constants);
            if (moved) std::memcpy(part.instance.rows, o.rows, sizeof o.rows), put(part);
        }
        if (moved) for (const int g : p.groups) {
            const gr::Vec3 m = group_middles_[size_t(g)];
            const float* r = p.rows;
            groups_[size_t(g)] = {r[0] * m.x + r[1] * m.y + r[2] * m.z + r[3], r[4] * m.x + r[5] * m.y + r[6] * m.z + r[7], r[8] * m.x + r[9] * m.y + r[10] * m.z + r[11]};
        }
    }
}

constexpr float kCell = 2;
constexpr Sint32 kAround[3] = {48, 16, 48}; // the running game's grid, in cells: 96 by 32 by 96 m
constexpr Uint32 kMostLights = 1024, kMostListed = 1 << 16; // and what it holds

void LevelRenderer::fill_grid(Grid& grid, const std::vector<Light>& lights) const {
    constexpr size_t kMost = 48; // lights in a cell: the brightest there
    grid.records.clear(), grid.entries.clear(), grid.lists.clear();
    grid.fullest = grid.cut = 0;
    for (const Light& l : lights) {
        const float most = std::max({l.color[0], l.color[1], l.color[2]}) * l.visibility;
        if (most <= 0 || l.end <= 0 || l.type < Light::Strip || l.type > Light::Spot) continue; // (off until a script lights it)
        const auto& line = l.axis[l.type == Light::Strip ? 0 : 2];
        const Uint32 id = Uint32(grid.records.size());
        const float reach = l.end + (l.type == Light::Strip ? l.outer : 0);
        grid.records.push_back({{l.position[0], l.position[1], l.position[2], reach},
                           {l.color[0] * l.visibility, l.color[1] * l.visibility, l.color[2] * l.visibility, std::min(l.begin, l.end)},
                           {line[0], line[1], line[2], float(l.type)},
                           {l.outer, l.inner, l.features & Light::SoftDiffuse ? l.softness : 0.0f, l.features & Light::Specular ? l.gloss : 0.0f},
                           {l.defocus, l.end, 0, 0}});
        int from[3], to[3];
        for (size_t a = 0; a < 3; a++) {
            from[a] = std::max(0, int(std::floor((l.position[a] - reach - grid_[a]) / kCell)));
            to[a] = std::min(grid_size_[a] - 1, int(std::floor((l.position[a] + reach - grid_[a]) / kCell)));
        }
        for (int z = from[2]; z <= to[2]; z++)
            for (int y = from[1]; y <= to[1]; y++)
                for (int x = from[0]; x <= to[0]; x++) {
                    const int at[3] = {x, y, z};
                    float away = 0;
                    for (size_t a = 0; a < 3; a++) {
                        const float lo = grid_[a] + float(at[a]) * kCell, d = std::max({lo - l.position[a], l.position[a] - lo - kCell, 0.0f});
                        away += d * d;
                    }
                    away = std::sqrt(away);
                    if (away >= reach) continue;
                    if (l.type == Light::Spot && l.outer > 0) { // a cell its cone misses (the ball around the cell against it)
                        const float ball = kCell * 0.867f;
                        float along = 0, whole = 0;
                        for (size_t a = 0; a < 3; a++) {
                            const float v = grid_[a] + (float(at[a]) + 0.5f) * kCell - l.position[a];
                            along += v * line[a], whole += v * v;
                        }
                        if (l.outer * std::sqrt(std::max(whole - along * along, 0.0f)) - along * std::sqrt(std::max(1 - l.outer * l.outer, 0.0f)) > ball) continue;
                    }
                    const float past = std::max(away - l.begin, 0.0f), part = std::min(past / std::max(reach - l.begin, 1e-4f), 1.0f);
                    const float fall = (1 - part * part * (3 - 2 * part)) / (past * past + std::max(l.defocus, 1e-4f));
                    grid.entries.push_back({Uint32(x + grid_size_[0] * (y + grid_size_[1] * z)), std::bit_cast<Uint32>(most * fall), id});
                }
    }
    // By cell, the brightest first (a positive number's bits are in its order).
    std::sort(grid.entries.begin(), grid.entries.end(), [](const auto& a, const auto& b) { return a[0] != b[0] ? a[0] < b[0] : a[1] != b[1] ? a[1] > b[1] : a[2] > b[2]; });
    grid.table.assign(size_t(grid_size_[0]) * size_t(grid_size_[1]) * size_t(grid_size_[2]) * 2, 0);
    for (size_t i = 0; i < grid.entries.size();) {
        const Uint32 cell = grid.entries[i][0];
        size_t end = i;
        while (end < grid.entries.size() && grid.entries[end][0] == cell) end++;
        const size_t count = std::min(end - i, kMost);
        grid.fullest = std::max(grid.fullest, end - i);
        grid.cut += end - i > kMost;
        grid.table[cell * 2] = Uint32(grid.lists.size());
        grid.table[cell * 2 + 1] = Uint32(count);
        for (size_t k = 0; k < count; k++) grid.lists.push_back(grid.entries[i + k][2]);
        i = end;
    }
    if (grid.records.empty()) grid.records.push_back({});
    if (grid.lists.empty()) grid.lists.push_back(0);
}

void LevelRenderer::make_grid(const std::vector<Light>& lights, gr::Vec3 low, gr::Vec3 high) {
    if (live_) {
        std::copy_n(kAround, 3, grid_size_);
        const Uint32 sizes[3] = {kMostLights * Uint32(sizeof(LightRecord)), Uint32(kAround[0] * kAround[1] * kAround[2]) * 8, kMostListed * 4};
        SDL_GPUBuffer** const buffers[3] = {&lights_, &cells_, &lists_};
        for (int k = 0; k < 3; k++) {
            const SDL_GPUBufferCreateInfo info{SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, sizes[k], 0};
            *buffers[k] = SDL_CreateGPUBuffer(gpu_.device(), &info);
        }
        const SDL_GPUTransferBufferCreateInfo info{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, sizes[0] + sizes[1] + sizes[2], 0};
        light_staging_ = SDL_CreateGPUTransferBuffer(gpu_.device(), &info);
        if (!lights_ || !cells_ || !lists_ || !light_staging_) fail("the lights' grid");
        summary_ = "; lights as the game has them";
        return;
    }
    grid_[0] = low.x; grid_[1] = low.y; grid_[2] = low.z; grid_[3] = kCell;
    const float size[3] = {high.x - low.x, high.y - low.y, high.z - low.z};
    for (int a = 0; a < 3; a++) grid_size_[a] = std::clamp(int(std::ceil(size[a] / kCell)), 1, 256);
    Grid grid;
    fill_grid(grid, lights);
    char text[200];
    std::snprintf(text, sizeof text, "; %zu of %zu lights lit, grid %d x %d x %d, at most %zu in a cell, %zu cells cut", grid.records.size(), lights.size(), grid_size_[0], grid_size_[1],
                  grid_size_[2], grid.fullest, grid.cut);
    summary_ = text;
    gr::Uploader up(gpu_.device());
    lights_ = up.buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, grid.records.data(), Uint32(grid.records.size() * sizeof(LightRecord)));
    cells_ = up.buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, grid.table.data(), Uint32(grid.table.size() * 4));
    lists_ = up.buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, grid.lists.data(), Uint32(grid.lists.size() * 4));
    if (!up.submit() || !lights_ || !cells_ || !lists_) fail("the lights' grid");
}

void LevelRenderer::light_around(SDL_GPUCommandBuffer* cmd, gr::Vec3 eye) {
    const Uint64 began = SDL_GetTicksNS();
    const float at[3] = {eye.x, eye.y, eye.z};
    for (int a = 0; a < 3; a++) grid_[a] = (std::floor(at[a] / kCell) - float(kAround[a] / 2)) * kCell;
    grid_[3] = kCell;
    lit_.clear();
    for (const auto& [id, light] : live_lights_) lit_.push_back(light);
    fill_grid(now_, lit_);
    if (now_.records.size() > kMostLights) now_.records.resize(kMostLights); // (lists that name one past these read zeros or another's)
    if (now_.lists.size() > kMostListed) now_.lists.resize(kMostListed);
    auto* const out = static_cast<Uint8*>(SDL_MapGPUTransferBuffer(gpu_.device(), light_staging_, true));
    if (!out) return;
    const struct { const void* from; size_t bytes; SDL_GPUBuffer* to; } parts[3] = {
        {now_.records.data(), now_.records.size() * sizeof(LightRecord), lights_}, {now_.table.data(), now_.table.size() * 4, cells_}, {now_.lists.data(), now_.lists.size() * 4, lists_}};
    size_t offset = 0;
    for (const auto& p : parts) std::memcpy(out + offset, p.from, p.bytes), offset += p.bytes;
    SDL_UnmapGPUTransferBuffer(gpu_.device(), light_staging_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    offset = 0;
    for (const auto& p : parts) {
        const SDL_GPUTransferBufferLocation from{light_staging_, Uint32(offset)};
        const SDL_GPUBufferRegion to{p.to, 0, Uint32(p.bytes)};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
        offset += p.bytes;
    }
    SDL_EndGPUCopyPass(copy);
    live_stats_.lights = lit_.size();
    live_stats_.light_ms = double(SDL_GetTicksNS() - began) / 1e6;
}

void LevelRenderer::make_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, [[maybe_unused]] bool foveated) {
    made_ = {color, depth, views, foveated};
    auto shader = [&](const unsigned char* code, size_t size, bool vertex) {
        SDL_GPUShader* s = gpu_.create_shader({code, size, "", "", "", ""}, vertex, vertex ? 0 : 4, vertex ? 1 : 2, vertex ? 0 : 3);
        if (!s) fail("a shader");
        return s;
    };
#define ISO_SHADER(name, vertex) (views > 1 ? shader(shaders::name##_multiview_spv, sizeof shaders::name##_multiview_spv, vertex) : shader(shaders::name##_spv, sizeof shaders::name##_spv, vertex))
    SDL_GPUShader *vs = ISO_SHADER(level_vert, true), *fs = ISO_SHADER(level_frag, false), *cut = ISO_SHADER(level_frag_cutout, false);
#undef ISO_SHADER
    const SDL_GPUVertexBufferDescription buffers[2] = {{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}, {1, sizeof(Instance), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}};
    const SDL_GPUVertexAttribute attributes[11] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},      {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, 12},
                                                  {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, 16}, {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 20},
                                                  {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 28}, {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
                                                  {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16},     {7, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32},
                                                  {8, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 48},     {9, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 64},
                                                  {10, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 80}};
    for (int k = 0; k < Kinds; k++) for (int front = 0; front < 2; front++) {
        SDL_GPUColorTargetDescription target{};
        target.format = color;
        if (k == Blended) {
            target.blend_state.enable_blend = true;
            target.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE; // (the shader has weighed it)
            target.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
            target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        }
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs;
        info.fragment_shader = k == Cutout ? cut : fs;
        info.vertex_input_state = {buffers, 2, attributes, 11};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = front ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_CLOCKWISE; // (no placement mirrors)
        info.rasterizer_state.enable_depth_clip = true;
        info.multisample_state.sample_count = samples;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = k != Blended;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
        info.target_info = {&target, 1, depth, true, 0, 0, 0};
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views > 1) {
            info.props = SDL_CreateProperties();
            SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views);
        }
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
        if (foveated && info.props) SDL_SetBooleanProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        pipelines_[k][front] = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
        if (info.props) SDL_DestroyProperties(info.props);
        if (!pipelines_[k][front]) fail("a pipeline");
    }
    for (SDL_GPUShader* s : {vs, fs, cut}) SDL_ReleaseGPUShader(gpu_.device(), s);
}

void LevelRenderer::set_samples(SDL_GPUSampleCount samples) {
    SDL_WaitForGPUIdle(gpu_.device());
    for (auto& kind : pipelines_) for (auto*& p : kind) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), p), p = nullptr;
    make_pipelines(made_.color, made_.depth, samples, made_.views, made_.foveated);
}

LevelRenderer::~LevelRenderer() {
    SDL_GPUDevice* d = gpu_.device();
    for (auto& kind : pipelines_) for (auto* p : kind) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto* b : {vertices_, indices_, instances_, lights_, cells_, lists_}) SDL_ReleaseGPUBuffer(d, b);
    SDL_ReleaseGPUTransferBuffer(d, staging_);
    if (light_staging_) SDL_ReleaseGPUTransferBuffer(d, light_staging_);
    for (auto* t : textures_) SDL_ReleaseGPUTexture(d, t);
    SDL_ReleaseGPUTexture(d, flat_);
}

void LevelRenderer::prepare(SDL_GPUCommandBuffer* cmd, const Views& views) {
    // The four side planes of each view, from its matrix's rows; a part is drawn when a view may see it.
    float planes[2][4][4];
    for (int v = 0; v < views.count; v++)
        for (int side = 0; side < 4; side++) {
            float* p = planes[v][side];
            for (int c = 0; c < 4; c++) p[c] = views.view_proj[v].at(3, c) + (side & 1 ? -1.0f : 1.0f) * views.view_proj[v].at(side / 2, c);
            const float len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            for (int c = 0; c < 4; c++) p[c] /= len;
        }
    drawn_.clear();
    const Uint64 began = SDL_GetTicksNS();
    const gr::Vec3 eye = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    if (live_) light_around(cmd, eye);
    away_.resize(groups_.size());
    for (size_t i = 0; i < groups_.size(); i++) away_[i] = culling.lods ? gr::length(groups_[i] - eye) * culling.lod_scale : 0;
    const bool walls = culling.occlusion && !occluders_.empty();
    if (walls) {
        std::thread other; // the second eye's, beside the first's
        if (views.count > 1) other = std::thread([&] { occlusion_[1].draw(occluders_, views.view_proj[1]); });
        occlusion_[0].draw(occluders_, views.view_proj[0]);
        if (other.joinable()) other.join();
    }
    auto in_view = [&](const gr::Vec3& center, const gr::Vec3 (&half)[3], float radius) {
        for (int v = 0; v < views.count; v++) {
            bool seen = true;
            for (const auto& plane : planes[v])
                if (plane[0] * center.x + plane[1] * center.y + plane[2] * center.z + plane[3] < -radius) { seen = false; break; }
            if (seen && !(walls && occlusion_[size_t(v)].hides(center, half))) return true;
        }
        return false;
    };
    cell_seen_.resize(part_cells_.size());
    for (size_t i = 0; i < part_cells_.size(); i++) {
        const Cell& c = part_cells_[i];
        const gr::Vec3 h = (c.high - c.low) * 0.5f, half[3] = {{h.x, 0, 0}, {0, h.y, 0}, {0, 0, h.z}};
        cell_seen_[i] = in_view((c.low + c.high) * 0.5f, half, gr::length(h));
    }
    auto* out = static_cast<Instance*>(SDL_MapGPUTransferBuffer(gpu_.device(), staging_, true));
    if (!out) return;
    Uint32 at = 0;
    for (const Batch& b : batches_) {
        const Uint32 first = at;
        const bool blended = surfaces_[size_t(b.surface)].kind == Blended;
        float nearest = 1e9f;
        for (size_t i = b.first; i < b.first + b.count; i++) {
            const Part& p = parts_[i];
            if (live_ && !places_[size_t(p.place)].shown) continue;
            if (p.cell >= 0 && !cell_seen_[size_t(p.cell)]) continue;
            if (p.group >= 0 && (away_[size_t(p.group)] < p.from || away_[size_t(p.group)] >= p.to)) continue;
            const float away = gr::length(p.center - views.eye[0]) - p.radius;
            if (p.radius < 0.002f * away) continue; // under about a pixel or two
            const bool seen = in_view(p.center, p.half, p.radius);
            if (!seen) continue;
            out[at++] = p.instance;
            // What is seen through is drawn one by one, so that its order never hangs on what else is in view.
            if (blended) drawn_.push_back({b.geometry, b.surface, at - 1, 1, gr::length(p.center - eye)});
            nearest = std::min(nearest, away);
        }
        if (at > first && !blended) drawn_.push_back({b.geometry, b.surface, first, at - first, nearest});
    }
    SDL_UnmapGPUTransferBuffer(gpu_.device(), staging_);
    cull_ms_ = double(SDL_GetTicksNS() - began) / 1e6;
    // Solid ones first, the nearest first; blended ones last, the farthest first.
    std::stable_sort(drawn_.begin(), drawn_.end(), [&](const Drawn& a, const Drawn& b) {
        const Kind ka = surfaces_[size_t(a.surface)].kind, kb = surfaces_[size_t(b.surface)].kind;
        return ka != kb ? ka < kb : ka == Blended ? a.nearest > b.nearest : a.nearest < b.nearest;
    });
    if (!at) return;
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    const SDL_GPUTransferBufferLocation from{staging_, 0};
    const SDL_GPUBufferRegion to{instances_, 0, Uint32(at * sizeof(Instance))};
    SDL_UploadToGPUBuffer(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
}

DrawStats LevelRenderer::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Look& look) {
    DrawStats stats;
    stats.cull_ms = cull_ms_;
    if (drawn_.empty()) return stats;
    struct { float eye[2][4]; float grid[4]; Sint32 size[4]; float look[4]; } frame{};
    for (int v = 0; v < 2; v++) { const gr::Vec3 e = views.eye[v < views.count ? v : 0]; frame.eye[v][0] = e.x; frame.eye[v][1] = e.y; frame.eye[v][2] = e.z; }
    frame.eye[0][3] = look.bias; frame.eye[1][3] = look.depth_in_alpha;
    std::copy_n(grid_, 4, frame.grid);
    std::copy_n(grid_size_, 4, frame.size);
    frame.look[0] = look.exposure; frame.look[1] = look.ambient; frame.look[2] = look.srgb_target; frame.look[3] = look.albedo;
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    SDL_PushGPUVertexUniformData(cmd, 0, matrices, sizeof matrices);
    SDL_PushGPUFragmentUniformData(cmd, 0, &frame, sizeof frame);
    int bound = -1, surface = -1;
    for (const Drawn& d : drawn_) {
        const Surface& s = surfaces_[size_t(d.surface)];
        const int front = culling.faces && !s.two_sided;
        if (s.kind * 2 + front != bound) {
            bound = s.kind * 2 + front;
            SDL_BindGPUGraphicsPipeline(pass, pipelines_[s.kind][front]);
            const SDL_GPUBufferBinding vb[2] = {{vertices_, 0}, {instances_, 0}}, ib{indices_, 0};
            SDL_BindGPUVertexBuffers(pass, 0, vb, 2);
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_GPUBuffer* const storage[3] = {lights_, cells_, lists_};
            SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, 3);
        }
        if (d.surface != surface) {
            surface = d.surface;
            SDL_GPUTextureSamplerBinding t[4];
            for (int k = 0; k < 4; k++) t[k] = {s.textures[k], gpu_.sampler(false, false)};
            SDL_BindGPUFragmentSamplers(pass, 0, t, 4);
            SDL_PushGPUFragmentUniformData(cmd, 1, s.tint, offsetof(Surface, textures));
        }
        const Geometry& g = geometry_[size_t(d.geometry)];
        SDL_DrawGPUIndexedPrimitives(pass, g.index_count, d.count, g.first_index, g.vertex, d.first);
        stats.batches++;
        stats.instances += d.count;
        stats.triangles += size_t(g.index_count) / 3 * d.count;
    }
    return stats;
}

} // namespace iso
