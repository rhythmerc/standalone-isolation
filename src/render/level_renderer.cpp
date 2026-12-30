#include "render/level_renderer.h"
#include "render/chain.h"

#include "render/grade.h"

#include "render/shaders/spirv/level_frag.h"
#include "render/shaders/spirv/level_frag_cutout.h"
#include "render/shaders/spirv/level_frag_cutout_multiview.h"
#include "render/shaders/spirv/level_frag_multiview.h"
#include "render/shaders/spirv/level_frag_whole.h"
#include "render/shaders/spirv/level_frag_whole_cutout.h"
#include "render/shaders/spirv/level_frag_whole_cutout_multiview.h"
#include "render/shaders/spirv/level_frag_whole_multiview.h"
#include "render/shaders/spirv/level_vert.h"
#include "render/shaders/spirv/nothing_frag.h"
#include "render/shaders/spirv/level_vert_multiview.h"
#include "render/shaders/spirv/level_vert_skinned.h"
#include "render/shaders/spirv/level_vert_skinned_multiview.h"
#include "render/shaders/generated/movers_frag.h"
#include "render/shaders/spirv/movers_vert.h"
#include "render/shaders/spirv/movers_vert_multiview.h"
#include "render/shaders/spirv/movers_vert_skinned.h"
#include "render/shaders/spirv/movers_vert_skinned_multiview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string_view>
#include <thread>

namespace iso {
namespace {

struct Vertex { float position[3]; int8_t normal[4], tangent[4]; float uv[2]; uint8_t color[4]; uint16_t lightmap[2]; };
struct Skin { std::array<uint8_t, 4> bones, weights; };
constexpr Uint32 kMostMovers = 1024;
constexpr Uint32 kMostBones = 7200, kMostFigureParts = 4096; // (the first as the game has it)
enum Flag : Uint32 { Normal = 1, Dielectric = 2, MetalMask = 4, Emissive = 8, AlphaMap = 16, AlphaRed = 32, Glass = 64, VertexColor = 128, Gray = 256, IsBlended = 512, Eye = 1024, Dirt = 2048, DirtOver = 4096, Noise = 8192, Shaded = 16384, NoiseCuts = 32768, VertexAlpha = 65536, DecalCuts = 131072, Coated = 262144, Mirrors = 524288, ShadeMap = 1 << 20, Worn = 1 << 21, Fuzz = 1 << 22, Domed = 1 << 23, Adds = 1 << 24 }; // level.frag's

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

// The buttons that a finger presses, by their models: the middle of the front of what moves, the way it faces, its size, and how deep it goes back.
// (cut: how far from its middle what moves goes, if farther than a finger is to push it; whole: a mesh moves as it is, or not at all, and all that do are one button.)
// (low, high: the box that what moves is in, for a key among others. What moves in several meshes is one button then, too.)
// (least: of how many triangles it is made. The box of the second level's fence has two small dark buttons, of the same model, beside the red one.)
struct ButtonShape { const char* model; gr::Vec3 at, out; float radius, deep; size_t least = 12; float cut = 0; bool whole = false; gr::Vec3 low{}, high{}; };
const ButtonShape kButtons[] = {{"CUBICLE_SHOWER\\CUBICLE_SHOWER_DISPLAY", {-0.5914f, 1.26565f, 0.0027f}, {1, 0, 0}, 0.0419f, 0.0135f},
                                {"PUSHBUTTON_A\\PUSHBUTTON_A_DISPLAY", {0, 0.0125f, 0}, {0, 1, 0}, 0.0172f, 0.013f, 100},
                                {"HABITATION\\BOOMBOX\\BOOMBOX_DISPLAY", {0.0027f, 0.3595f, -0.028f}, {0, 1, 0}, 0.026f, 0.0125f, 1, 0.048f, true},   // (a radio's: a key on its top, with a sign on it)
                                {"WALL_GENERATOR\\WALL_GENERATOR_DISPLAY", {0, 0, 0}, {0, 1, 0}, 0.024f, 0.03f, 1, 0.045f, true}, // (what starts a generator)
                                {"POWER_GENERATOR_CONTROL\\POWER_GENERATOR_CONTROL_DISPLAY", {0.3215f, 1.1374f, -0.1294f}, {1, 0, 0}, 0.0266f, 0.0135f, 100, 0.03f}, // (and one that stands on the floor)
                                {"GENERIC\\AUDIO_RECORDER\\AUDIO_RECORDER_DISPLAY", {-0.1198f, 0.1008f, 0.0341f}, {-0.37f, 0.929f, 0}, 0.0122f, 0.02f, 2, 0, false, {-0.1318f, 0.0830f, 0.0215f}, {-0.0948f, 0.1095f, 0.0467f}}}; // (a tape recorder's PLAY, beside the red one)

// A surface's tints and where its pictures start, from its placement's constants.
template <typename I> void set_constants(I& instance, const uint8_t* from) {
    std::memcpy(instance.vertex_scale, from, 16);
    std::memcpy(instance.diffuse_scale, from + 16, 16);
    float more[2]; // an offset before the scale
    std::memcpy(instance.atlas, from + 48, 16);
    std::memcpy(more, from + 72, 8);
    for (int k = 0; k < 2; k++) instance.atlas[k] += more[k] * instance.atlas[2 + k];
}

// A color, how strong, and whether the picture gives brightness alone, in one number (0: as the material says): its parts' roots, of the
// largest, 8 bits each; 7 bits of how large that is, in fourths of a power of two, for the parts to make up the rest.
Uint32 packed(const Emits& e) {
    if (!(e.flags & Emits::Known)) return 0;
    const float much = e.flags & Emits::Off ? 0 : e.strength * std::max({e.tint[0], e.tint[1], e.tint[2]});
    const int power = much > 0 ? std::clamp(int(std::ceil(std::log2(much) * 4)) + 32, 1, 63) : 1;
    const float most = std::exp2(float(power - 32) / 4);
    Uint32 out = Uint32(power) << 24 | (e.flags & Emits::Absolute ? 1u << 30 : 0) | (e.flags & Emits::Recolored ? 1u << 31 : 0);
    if (much > 0) for (size_t k = 0; k < 3; k++) out |= Uint32(std::lround(std::sqrt(std::clamp(e.tint[k] * e.strength / most, 0.0f, 1.0f)) * 255)) << (8 * k);
    return out;
}

// Where each family of the game's shaders has what we draw with (bits of its features, texture slots, parameters; -1:
// nowhere): docs/RENDERER.md. Its own rules for skin, hair and eyes are not here yet.
struct Family {
    int family;
    int two_sided, blended[3], cutout, plastic, vertex_color, no_vertex_color, metal, glass, emissive, normal, specular, alpha, alpha_red;             // features
    int t_diffuse, t_normal, t_specular, t_alpha;                                                                                                // textures
    int tint, uv, reflectance, specular_uv, gloss, fresnel, normal_uv, alpha_uv, opacity, lightness, glass_tint, density, emission, emission_strength; // parameters
};
constexpr Family kFamilies[] = {
    {17, 3, {4, 6, 43}, 7, 2, 0, 48, 47, 27, 35, 18, 22, 12, 13, 1, 3, 5, 0, 7, 6, 14, 15, 16, 3, 10, 5, 38, 21, 22, 20, 30, 29},          // CA_ENVIRONMENT
    {20, 3, {4, 10, 54}, 11, 2, 5, 21, -1, 38, 46, 29, 33, 23, 24, 3, 5, 7, 2, 16, 15, 23, 24, 25, 4, 19, 14, 47, 30, 31, 29, 39, 38},     // CA_CHARACTER
    {21, -1, {-1, -1, -1}, -1, -1, -1, -1, -1, -1, -1, 9, 12, -1, -1, 1, 3, 7, -1, 5, 4, 41, 43, 42, -1, 8, -1, -1, -1, -1, -1, -1, -1},   // CA_SKIN
    {22, -1, {-1, -1, -1}, -1, -1, -1, -1, -1, -1, -1, 11, 10, -1, -1, 1, 5, 4, -1, 2, 1, 5, 7, 6, -1, 8, -1, -1, -1, -1, -1, -1, -1},     // CA_HAIR
    {23, -1, {-1, -1, -1}, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 2, -1, -1, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}, // CA_EYE
    {24, -1, {-1, -1, -1}, -1, -1, 0, -1, -1, -1, -1, -1, -1, -1, -1, 0, -1, -1, -1, 3, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1},   // CA_SKIN_OCCLUSION: the dark about eyes and mouths, laid on the skin
    {60, 3, {4, 9, -1}, 10, 2, 5, -1, -1, -1, -1, 15, 17, -1, -1, 0, 1, 2, -1, 6, 5, 9, 10, 11, 4, 7, -1, -1, -1, -1, -1, -1, -1},         // CA_LOW_LOD_CHARACTER
};
const Family* family_of(int family) {
    for (const Family& f : kFamilies) if (f.family == family) return &f;
    return nullptr;
}

std::array<uint32_t, 4> key(uint32_t shader, const uint32_t* at) { return {shader, at[0], at[1], at[2]}; }

[[noreturn]] void fail(const char* what) { throw std::runtime_error(std::string(what) + ": " + SDL_GetError()); }

} // namespace

void LevelRenderer::set_part(Instance& instance, const uint8_t* constants) {
    static_assert(sizeof(Vertex) == kVertexBytes && Uint32(AlphaMap) == kAlphaMap && Uint32(AlphaRed) == kAlphaRed);
    set_constants(instance, constants);
}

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

// Her watch's dials are one mesh (WATCH, of each dress), and both show the same picture. In ours there are two, one above the other: which dial is which is told by where it is,
// the lower one being where a dial's own picture goes on downwards.
void LevelRenderer::find_watch(const Level& level, std::vector<Mesh>& meshes) {
    const Texture* picture = nullptr;
    std::set<int> done;
    std::vector<std::pair<int, Mesh>> hearts;
    for (const Renderable& r : level.renderables) {
        if (r.model_source || r.material_source || r.model < 0 || r.material < 0) continue;
        const Submesh& s = level.submeshes[size_t(r.model)];
        if (!s.name.starts_with("WATCH") || s.model.find("_FP\\") == std::string::npos) continue;
        const TextureRef* const t = materials_.texture(size_t(r.material), 3);
        if (!t || t->source || t->index < 0 || !own_.textures[size_t(t->index)].name.ends_with("\\player\\watch[d].tga")) continue;
        Mesh& m = meshes[size_t(r.model)];
        if (m.uvs.size() != m.positions.size() || m.indices.size() < 3) continue;
        picture = &own_.textures[size_t(t->index)];
        watch_materials_.insert(r.material);
        if (!done.insert(r.model).second) continue;
        gr::Vec3 down{};
        const auto at = [&](size_t v) { return gr::Vec3{m.positions[v][0], m.positions[v][1], m.positions[v][2]}; };
        for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
            const size_t a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
            const float u1 = m.uvs[b][0] - m.uvs[a][0], v1 = m.uvs[b][1] - m.uvs[a][1], u2 = m.uvs[c][0] - m.uvs[a][0], v2 = m.uvs[c][1] - m.uvs[a][1], turn = u1 * v2 - u2 * v1;
            down = down + ((at(c) - at(a)) * u1 - (at(b) - at(a)) * u2) * (turn < 0 ? -1.0f : 1.0f); // (by its size in the picture)
        }
        float low = 1e9f, high = -1e9f;
        for (size_t v = 0; v < m.uvs.size(); v++) low = std::min(low, gr::dot(at(v), down)), high = std::max(high, gr::dot(at(v), down));
        float most = 0;
        std::array<size_t, 3> plate{}; // the lower dial's greatest triangle: where a place in the picture is
        for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
            const size_t a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
            const float turn = std::abs((m.uvs[b][0] - m.uvs[a][0]) * (m.uvs[c][1] - m.uvs[a][1]) - (m.uvs[c][0] - m.uvs[a][0]) * (m.uvs[b][1] - m.uvs[a][1]));
            if (turn > most && std::min({gr::dot(at(a), down), gr::dot(at(b), down), gr::dot(at(c), down)}) > (low + high) / 2) most = turn, plate = {a, b, c};
        }
        if (const auto [a, b, c] = plate; most > 0.01f && m.bones.size() == m.uvs.size()) {
            const auto h = WatchFace::heart();
            const float u1 = m.uvs[b][0] - m.uvs[a][0], v1 = m.uvs[b][1] - m.uvs[a][1], u2 = m.uvs[c][0] - m.uvs[a][0], v2 = m.uvs[c][1] - m.uvs[a][1], turn = u1 * v2 - u2 * v1;
            Mesh heart;
            for (int k = 0; k < 4; k++) {
                const float u = h[k & 1 ? 2 : 0] - m.uvs[a][0], v = h[k & 2 ? 3 : 1] - m.uvs[a][1];
                const gr::Vec3 p = at(a) + (at(b) - at(a)) * ((u * v2 - u2 * v) / turn) + (at(c) - at(a)) * ((u1 * v - u * v1) / turn) + gr::Vec3{m.normals[a][0], m.normals[a][1], m.normals[a][2]} * 0.0003f;
                heart.positions.push_back({p.x, p.y, p.z}), heart.normals.push_back(m.normals[a]), heart.uvs.push_back({0, 0}), heart.sides.push_back(1);
                heart.bones.push_back(m.bones[a]), heart.weights.push_back(m.weights[a]);
            }
            heart.indices = {0, 1, 2, 2, 1, 3, 0, 2, 1, 2, 3, 1};
            hearts.emplace_back(r.model, std::move(heart));
        }
        for (size_t v = 0; v < m.uvs.size(); v++) m.uvs[v][1] = (std::clamp(m.uvs[v][1], 0.004f, 0.996f) + (gr::dot(at(v), down) > (low + high) / 2 ? 1 : 0)) / 2;
    }
    for (auto& [of, heart] : hearts) watch_hearts_[of] = int(meshes.size()), meshes.push_back(std::move(heart));
    if (!picture) return;
    const Pixels px = decode_top(own_, *picture);
    if (px.rgba.empty()) { watch_materials_.clear(); return; }
    watch_ = std::make_unique<WatchFace>(px.rgba.data(), px.width, px.height);
    Uint32 bytes = 0, levels = 0;
    for (Uint32 w = WatchFace::kSide, h = 2 * WatchFace::kSide; ; w = std::max(w / 2, 1u), h /= 2) {
        bytes += w * h * 4, levels++;
        if (h == 1) break;
    }
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D, info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = WatchFace::kSide, info.height = 2 * WatchFace::kSide, info.layer_count_or_depth = 1, info.num_levels = levels;
    const SDL_GPUTransferBufferCreateInfo from{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes * 2, 0};
    watch_staging_ = SDL_CreateGPUTransferBuffer(gpu_.device(), &from);
    for (SDL_GPUTexture*& t : watch_pictures_) if ((t = SDL_CreateGPUTexture(gpu_.device(), &info))) textures_.push_back(t);
    if (!watch_pictures_[0] || !watch_pictures_[1] || !watch_staging_) fail("the watch's pictures");
}

// Whether her heart is all there on it now, or faint. The smoothing over time would leave it in between all the time, blinking as fast as it may: so as the picture changes, it is to take it as new.
void LevelRenderer::beat_watch() {
    watch_new_ = 0;
    if (!watch_pictures_[1] || !effects.watch) return;
    const Uint64 now = SDL_GetTicksNS();
    watch_at_ += watch_last_ ? std::min(double(now - watch_last_) * 1e-9, 0.25) / double(WatchFace::beat(health)) : 0, watch_last_ = now;
    if (watch_beat >= 0) watch_beat = std::fmod(watch_beat + watch_frame, 1.0f);
    const double at_beat = watch_beat >= 0 ? double(watch_beat) : watch_at_ - std::floor(watch_at_);
    const bool heart = at_beat < double(WatchFace::kThere);
    watch_whole_ = WatchFace::steps(health) != watch_shows_;
    if (heart != watch_heart_ || watch_whole_) watch_new_ = 1;
    watch_heart_ = heart;
}

// The pictures are made anew only as the bar goes a step up or down.
void LevelRenderer::draw_watch(SDL_GPUCommandBuffer* cmd) {
    const int steps = effects.watch ? WatchFace::steps(health) : -1;
    if (!watch_pictures_[1]) return;
    for (const int s : watch_surfaces_) surfaces_[size_t(s)].textures[0] = watch_pictures_[watch_heart_];
    if (steps == watch_shows_) return;
    auto* const to = static_cast<Uint8*>(SDL_MapGPUTransferBuffer(gpu_.device(), watch_staging_, true));
    if (!to) return;
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    std::vector<SDL_GPUTextureTransferInfo> from;
    std::vector<SDL_GPUTextureRegion> regions;
    Uint32 at = 0;
    for (const bool heart : {false, true}) {
        std::vector<Uint32> level = watch_->picture(steps, !heart);
        for (Uint32 w = WatchFace::kSide, h = 2 * WatchFace::kSide, k = 0; ; k++) {
            std::memcpy(to + at, level.data(), size_t(w) * h * 4);
            SDL_GPUTextureTransferInfo part{};
            part.transfer_buffer = watch_staging_, part.offset = at;
            SDL_GPUTextureRegion region{};
            region.texture = watch_pictures_[heart], region.mip_level = k, region.w = w, region.h = h, region.d = 1;
            from.push_back(part), regions.push_back(region);
            at += w * h * 4;
            if (h == 1) break;
            const Uint32 nw = std::max(w / 2, 1u), nh = h / 2, across = w > 1 ? 2 : 1;
            for (Uint32 y = 0; y < nh; y++) for (Uint32 x = 0; x < nw; x++) { // (in place: what is written lies before what is still to be read)
                Uint32 out = 0;
                for (int c = 0; c < 32; c += 8) {
                    Uint32 sum = across;
                    for (Uint32 j = 0; j < 2; j++) for (Uint32 i = 0; i < across; i++) sum += level[size_t(y * 2 + j) * w + x * across + i] >> c & 255;
                    out |= sum / (2 * across) << c;
                }
                level[size_t(y) * nw + x] = out;
            }
            w = nw, h = nh;
        }
    }
    SDL_UnmapGPUTransferBuffer(gpu_.device(), watch_staging_);
    for (size_t k = 0; k < from.size(); k++) SDL_UploadToGPUTexture(copy, &from[k], &regions[k], regions[k].mip_level == 0);
    SDL_EndGPUCopyPass(copy);
    watch_shows_ = steps;
}

void LevelRenderer::load_gobos(gr::Uploader& up) {
    constexpr uint32_t kSide = 128, kAcross = 8; // level.frag's
    std::vector<Uint32> all(size_t(kSide * kAcross) * (kSide * kAcross));
    for (const Material& m : materials_.materials) {
        if (materials_.shaders[size_t(m.shader)].family != 27 || m.textures.empty() || m.textures[0].index < 0) continue;
        const TextureRef r = m.textures[0];
        const TexturePack& pack = r.source ? shared_ : own_;
        const std::pair at{int(r.source), int(r.index)};
        if (size_t(r.index) >= pack.textures.size() || gobo_at_.contains(at) || gobo_at_.size() == kAcross * kAcross) continue;
        const Pixels p = decode_top(pack, pack.textures[size_t(r.index)]);
        if (p.rgba.empty()) continue;
        const uint32_t n = uint32_t(gobo_at_.size()), left = n % kAcross * kSide, top = n / kAcross * kSide;
        for (uint32_t y = 0; y < kSide; y++) for (uint32_t x = 0; x < kSide; x++) { // each the mean of what it stands for
            const uint32_t x0 = x * p.width / kSide, y0 = y * p.height / kSide, x1 = std::max((x + 1) * p.width / kSide, x0 + 1), y1 = std::max((y + 1) * p.height / kSide, y0 + 1);
            uint32_t sum[4] = {};
            for (uint32_t v = y0; v < y1; v++) for (uint32_t u = x0; u < x1; u++) for (size_t k = 0; k < 4; k++) sum[k] += p.rgba[(size_t(v) * p.width + u) * 4 + k];
            const uint32_t count = (x1 - x0) * (y1 - y0);
            all[size_t(top + y) * (kSide * kAcross) + left + x] = sum[0] / count | sum[1] / count << 8 | sum[2] / count << 16 | sum[3] / count << 24;
        }
        double let = 0, most = 0; // how much of the light it lets through, over the round of it
        for (uint32_t y = 0; y < kSide; y++) for (uint32_t x = 0; x < kSide; x++) {
            const double u = (x + 0.5) / kSide * 2 - 1, v = (y + 0.5) / kSide * 2 - 1;
            if (u * u + v * v > 1) continue;
            const Uint32 t = all[size_t(top + y) * (kSide * kAcross) + left + x];
            for (const int k : {0, 8, 16}) let += (t >> k & 255) / 255.0 * ((t >> k & 255) / 255.0) / 3;
            most++;
        }
        gobo_at_.emplace(at, float(n + 1) + std::min(float(let / most), 0.99f));
    }
    gobos_ = up.texture_rgba(kSide * kAcross, kSide * kAcross, all.data(), false);
    if (!gobos_) fail("the lights' pictures");
    textures_.push_back(gobos_);
}

// Every room's cube, then those that materials name themselves, in one array: which one is an instance's choice, so that it breaks no batch.
void LevelRenderer::load_cubes(gr::Uploader& up, const Rooms& rooms) {
    constexpr uint32_t kSide = 128, kMips = 7; // (as all of the game's are; one of another size is left out)
    struct Record { float at[4], low[4], high[4], color[4]; }; // level.frag's
    std::vector<Record> records;
    std::vector<Uint8> texels;
    const size_t cube_bytes = [] { size_t n = 0; for (uint32_t m = 0; m < kMips; m++) n += size_t(kSide >> m) * (kSide >> m) * 24; return n; }();
    auto add = [&](const TexturePack& pack, int index, const Record& record) {
        if (index >= 0 && size_t(index) < pack.textures.size())
            if (Cube c = decode_cube(pack, pack.textures[size_t(index)]); c.side == kSide) {
                c.mips.resize(std::min<size_t>(c.mips.size(), kMips));
                for (size_t m = c.mips.size(); m < kMips; m++) { // (one without its smaller ones)
                    const size_t side = kSide >> m;
                    const std::vector<Uint8>& of = c.mips[m - 1];
                    std::vector<Uint8> made(side * side * 24);
                    for (size_t f = 0; f < 6; f++) for (size_t y = 0; y < side; y++) for (size_t x = 0; x < side; x++) for (size_t k = 0; k < 4; k++) {
                        const size_t at = (f * side * 2 + y * 2) * side * 2 + x * 2;
                        made[((f * side + y) * side + x) * 4 + k] = Uint8((of[at * 4 + k] + of[at * 4 + 4 + k] + of[(at + side * 2) * 4 + k] + of[(at + side * 2) * 4 + 4 + k] + 2) / 4);
                    }
                    c.mips.push_back(std::move(made));
                }
                for (const auto& mip : c.mips) texels.insert(texels.end(), mip.begin(), mip.end());
                records.push_back(record);
                return;
            }
        texels.resize(texels.size() + cube_bytes); // (black: nothing is mirrored)
        records.push_back(record);
    };
    for (const Room& r : rooms.rooms)
        add(own_, r.texture, {{r.at[0], r.at[1], r.at[2], r.low != r.high ? 1.0f : 0.0f}, {r.low[0], r.low[1], r.low[2], 0}, {r.high[0], r.high[1], r.high[2], 0}, {r.color[0], r.color[1], r.color[2], r.glow}});
    for (size_t m = 0; m < materials_.materials.size(); m++) {
        const Shader& s = materials_.shaders[size_t(materials_.materials[m].shader)];
        const TextureRef* t = s.family == 17 && (s.features >> 31 & 1) ? materials_.texture(m, 7) : nullptr;
        if (t && cube_at_.try_emplace({t->source, t->index}, int(records.size())).second) add(t->source ? shared_ : own_, t->index, {{}, {}, {}, {1, 1, 1, 1}});
    }
    if (records.empty()) add(own_, -1, {});
    rooms_ = up.buffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, records.data(), Uint32(records.size() * sizeof(Record)));

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_CUBE_ARRAY;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = info.height = kSide;
    info.layer_count_or_depth = Uint32(records.size() * 6);
    info.num_levels = kMips;
    if (!(cubes_ = SDL_CreateGPUTexture(gpu_.device(), &info))) fail("the rooms' cubes");
    textures_.push_back(cubes_);
    constexpr size_t kAtOnce = 32; // cubes
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, Uint32(std::min(records.size(), kAtOnce) * cube_bytes), 0};
    SDL_GPUTransferBuffer* const staging = SDL_CreateGPUTransferBuffer(gpu_.device(), &ti);
    for (size_t first = 0; first < records.size(); first += kAtOnce) {
        const size_t count = std::min(records.size() - first, kAtOnce);
        void* const to = staging ? SDL_MapGPUTransferBuffer(gpu_.device(), staging, true) : nullptr;
        SDL_GPUCommandBuffer* const cmd = to ? SDL_AcquireGPUCommandBuffer(gpu_.device()) : nullptr;
        if (!cmd) fail("the rooms' cubes");
        std::memcpy(to, texels.data() + first * cube_bytes, count * cube_bytes);
        SDL_UnmapGPUTransferBuffer(gpu_.device(), staging);
        SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
        size_t at = 0;
        for (size_t c = 0; c < count; c++) for (uint32_t m = 0; m < kMips; m++) for (Uint32 f = 0; f < 6; f++) {
            const Uint32 side = kSide >> m;
            const SDL_GPUTextureTransferInfo from{staging, Uint32(at), side, side};
            const SDL_GPUTextureRegion region{cubes_, m, Uint32(first + c) * 6 + f, 0, 0, 0, side, side, 1};
            SDL_UploadToGPUTexture(copy, &from, &region, false);
            at += size_t(side) * side * 4;
        }
        SDL_EndGPUCopyPass(copy);
        if (!SDL_SubmitGPUCommandBuffer(cmd)) fail("the rooms' cubes");
    }
    SDL_ReleaseGPUTransferBuffer(gpu_.device(), staging);
}

int LevelRenderer::surface(gr::Uploader& up, int material) {
    const auto [found, fresh] = surface_of_.try_emplace(material, int(surfaces_.size()));
    if (!fresh) return found->second;
    const size_t m = size_t(material);
    const Shader& shader = materials_.shaders[size_t(materials_.materials[m].shader)];
    const uint64_t features = shader.features;
    static constexpr Family kNone{};
    const Family& f = shader.family == 61 ? kNone : *family_of(shader.family);
    auto number = [&](int parameter, float otherwise) { const float* p = parameter < 0 ? nullptr : materials_.parameter(m, size_t(parameter), 1); return p ? *p : otherwise; };
    auto rgb = [&](int parameter, float* out, float otherwise) { const float* p = parameter < 0 ? nullptr : materials_.parameter(m, size_t(parameter), 3); for (int k = 0; k < 3; k++) out[k] = p ? p[k] : otherwise; };
    auto picture = [&](int slot) -> SDL_GPUTexture* {
        const TextureRef* r = slot < 0 ? nullptr : materials_.texture(m, size_t(slot));
        if (!r) return nullptr;
        const auto [it, first] = held_.try_emplace({r->source, r->index}, nullptr);
        if (first) {
            const TexturePack& pack = r->source ? shared_ : own_;
            it->second = texture(up, pack, pack.textures[size_t(r->index)]);
            if (up.staged() > (size_t(64) << 20)) up.submit();
        }
        return it->second;
    };
    Surface s{};
    if (shader.family == 61) {
        s.tint[3] = 1, s.kind = Blended, s.two_sided = true, s.flags[0] = IsBlended | Adds;
        std::fill_n(s.textures, 6, gpu_.white_texture()), s.textures[1] = flat_;
        if (SDL_GPUTexture* const light = picture(0)) s.textures[0] = light;
        surfaces_.push_back(s);
        return found->second;
    }
    // docs/RENDERER.md has what each parameter and feature does.
    auto feature = [&](int bit) { return bit >= 0 && (features >> bit & 1) != 0; };
    SDL_GPUTexture *diffuse = picture(f.t_diffuse), *normal = feature(f.normal) ? picture(f.t_normal) : nullptr, *specular = feature(f.specular) ? picture(f.t_specular) : nullptr;
    SDL_GPUTexture* alpha = feature(f.alpha) || f.family == 23 ? picture(f.t_alpha) : nullptr;
    rgb(f.tint, s.tint, 1); s.tint[3] = number(f.uv, 1);
    s.shine[0] = number(f.reflectance, 0.17f); s.shine[1] = number(f.specular_uv, 1); s.shine[2] = number(f.gloss, 0.5f); s.shine[3] = number(f.fresnel, 1);
    if (f.family == 17 && !feature(f.specular)) { s.shine[0] = 0.08f; s.shine[2] = 0; } // (as its shaders have it)
    s.numbers[0] = number(f.normal_uv, 1); s.numbers[1] = number(f.alpha_uv, 1); s.numbers[2] = number(f.opacity, 1);
    if (const float* t = f.tint < 0 ? nullptr : materials_.parameter(m, size_t(f.tint), 4)) s.numbers[2] *= t[3]; s.numbers[3] = number(f.lightness, 1);
    s.two_sided = feature(f.two_sided) || f.family == 22; // (hair is flat cards)
    rgb(f.glass_tint, s.glass, 1); s.glass[3] = number(f.density, 1);
    s.kind = feature(f.blended[0]) || feature(f.blended[1]) || feature(f.blended[2]) ? Blended : feature(f.cutout) || f.family == 22 ? Cutout : Solid;
    if (f.family == 24) s.face_shade = true, s.kind = Blended, std::fill_n(s.shine, 4, 0.0f);
    Uint32 flags = 0;
    if (f.family == 21 && number(10, 1) < 0.25f) normal = nullptr; // (how strong it is: only on fingernails, 0.15, which have a ribbed pipe's)
    if (normal) flags |= Normal;
    if (feature(f.plastic) || !feature(f.specular) || (f.family >= 21 && f.family <= 23)) flags |= Dielectric;
    if (feature(f.metal)) flags |= MetalMask;
    if (alpha && f.family != 23) flags |= AlphaMap;
    // (CathodeLib calls it the green channel; the shaders read red. A decal's picture has an alpha for each thing it covers: red its color, green the normal, blue the shine; but with 14 it is one, in the fourth.)
    if (feature(f.alpha_red) || (f.family == 17 && feature(43) && !feature(14))) flags |= AlphaRed;
    if (feature(f.glass)) flags |= Glass;
    const bool layered = f.family == 17 ? feature(52) || feature(34) : f.family == 20 && (feature(18) || feature(21));
    const bool colored = feature(f.vertex_color) && !feature(f.no_vertex_color); // (elsewhere it weighs layers)
    if (colored && !layered && (s.kind != Blended || f.family == 17)) flags |= VertexColor;
    if (colored && f.family == 17 && !feature(52) && s.kind == Blended) flags |= VertexAlpha;
    if (f.family == 24) flags |= VertexColor | VertexAlpha;
    if (s.kind == Blended) flags |= IsBlended;
    if (feature(f.emissive)) {
        flags |= Emissive;
        rgb(f.emission, s.emission, 1);
        if (s.emission[0] < 0 || s.emission[1] < 0 || s.emission[2] < 0) { // colors the picture's brightness
            flags |= Gray;
            for (int k = 0; k < 3; k++) s.emission[k] = std::abs(s.emission[k]);
        }
        // The tint's fourth: a share of the strength, or (negative) in its place.
        const float* t = materials_.parameter(m, size_t(f.emission), 4);
        const float strength = !t ? number(f.emission_strength, 1) : t[3] < 0 ? -t[3] : number(f.emission_strength, 1) * t[3];
        for (int k = 0; k < 3; k++) s.emission[k] *= strength;
        s.emission[3] = number(f.emission_strength, 1); // what a placement's own color is times
    }
    if (f.family == 21) s.shine[0] *= 0.04f; // (its picture says where skin shines, not how much: this much is ours)
    if (f.family == 23) {
        flags |= Eye;
        rgb(7, s.numbers, 1), rgb(8, s.emission, 1), rgb(9, s.glass, 1);
        s.emission[3] = std::max(number(1, 0.42f), 0.01f), s.glass[3] = std::clamp(number(3, 0.15f), 0.01f, 1.0f); // how large, how soft its edge
        s.shine[0] = 0.04f, s.shine[2] = 0.9f; // (ours too)
    }
    SDL_GPUTexture *dirt = nullptr, *noise = nullptr;
    if (f.family == 17) { // (the features' own numbers: only this family has them)
        dirt = feature(52) ? picture(14) : nullptr;
        noise = feature(48) ? picture(12) : nullptr;
        if (dirt) flags |= feature(53) ? Dirt : Dirt | DirtOver;
        if (noise) flags |= feature(43) || (feature(7) && !feature(52)) ? Noise | NoiseCuts : Noise;
        s.dirt[0] = number(48, 1); s.dirt[1] = number(39, 1); s.dirt[2] = number(47, 1); s.dirt[3] = number(49, 0);
        if (feature(2)) flags |= Coated;
        if (feature(43) && feature(7) && !feature(52)) { // (no dirt: its number says how opaque the tint is)
            const float* t = materials_.parameter(m, size_t(f.tint), 4);
            flags |= DecalCuts, s.dirt[2] = t ? t[3] : 1;
        }
        if (!feature(53)) s.dirt[2] = std::clamp(s.dirt[2], 0.0f, 1.0f);
        const float *shade = feature(34) ? materials_.vertex_parameter(m, 28, 3) : nullptr, *strength = materials_.vertex_parameter(m, 40, 1);
        if (shade) flags |= Shaded, std::copy_n(shade, 3, s.shade);
        s.shade[3] = strength ? *strength : 1;
    }
    if (f.family == 20) { // clothes, suits and gear: dirt as above, dimming; and what follows is theirs alone
        s.clothes = true;
        dirt = feature(18) ? picture(0) : nullptr;
        noise = feature(21) ? picture(1) : nullptr;
        if (dirt) flags |= Dirt;
        if (noise) flags |= Noise;
        s.dirt[0] = number(10, 1); s.dirt[1] = number(12, 1); s.dirt[2] = number(9, 1);
        const float* strength = materials_.vertex_parameter(m, 13, 1);
        s.shade[3] = strength ? *strength : 1;
        // (Two pictures go where this material has none of its own: no more are bound for them.)
        if (!alpha && feature(43) && (alpha = picture(10))) flags |= ShadeMap, rgb(35, s.shade, 0), s.numbers[1] = number(36, 1);
        if (!specular && !feature(f.glass) && feature(27) && (specular = picture(4))) flags |= Worn, rgb(18, s.glass, 1), s.shine[1] = number(17, 1);
        if (feature(39)) flags |= Fuzz, s.dirt[3] = feature(40) ? -number(32, 0) : number(32, 0); // (below 0: seen from straight ahead, too)
        if (feature(50)) flags |= Domed | Coated;
    }
    if (const TextureRef* t = f.family == 17 && feature(31) ? materials_.texture(m, 7) : nullptr) {
        flags |= Mirrors;
        s.flags[1] = Uint32(cube_at_.at({t->source, t->index}));
        s.flags[2] = std::bit_cast<Uint32>(number(24, 0)), s.flags[3] = std::bit_cast<Uint32>(number(25, 1)); // how much of it is light, how strong it is
    }
    if (watch_pictures_[1] && watch_materials_.contains(material)) diffuse = watch_pictures_[1], flags |= Emissive, std::fill_n(s.emission, 4, 0.0f), watch_surfaces_.insert(found->second);
    s.flags[0] = flags;
    s.textures[0] = diffuse ? diffuse : gpu_.white_texture();
    s.textures[1] = normal ? normal : flat_;
    s.textures[2] = specular ? specular : gpu_.white_texture();
    s.textures[3] = alpha ? alpha : gpu_.white_texture();
    s.textures[4] = dirt ? dirt : gpu_.white_texture();
    s.textures[5] = noise ? noise : gpu_.white_texture();
    surfaces_.push_back(s);
    return found->second;
}

// The two tables that light goes through to what is shown. The game's colours are the cube its first levels have on all the time;
// every level carries three of them, and a level without is shown by the curve alone.
void LevelRenderer::load_grades() {
    Grade grade;
    for (const Texture& t : own_.textures) {
        constexpr size_t bytes = size_t(Grade::kCube) * Grade::kCube * Grade::kCube * 4;
        const Image& i = t.best();
        if (!t.name.ends_with("\\lut\\instagram_g_gamma_2_0.dds") || i.width != Grade::kCube || i.height != Grade::kCube || i.depth != Grade::kCube || i.length < bytes) continue;
        std::ifstream in(own_.pak, std::ios::binary);
        in.seekg(std::streamoff(i.offset));
        grade.cube.resize(bytes);
        if (!in.read(reinterpret_cast<char*>(grade.cube.data()), std::streamsize(bytes))) grade.cube.clear();
        break;
    }
    if (grade.cube.empty()) std::printf("the level has no cube of colours: its curve alone\n");
    SDL_GPUDevice* const device = gpu_.device();
    const Uint32 side = Grade::kSide, bytes = side * side * side * 4;
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes * 2, 0};
    SDL_GPUTransferBuffer* const from = SDL_CreateGPUTransferBuffer(device, &ti);
    auto* const to = from ? static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(device, from, false)) : nullptr;
    if (!to) fail("the grade");
    for (int k = 0; k < 2; k++) std::memcpy(to + size_t(k) * bytes, grade.table(k == 1).data(), bytes);
    SDL_UnmapGPUTransferBuffer(device, from);
    SDL_GPUCommandBuffer* const cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* const copy = SDL_BeginGPUCopyPass(cmd);
    for (Uint32 k = 0; k < 2; k++) {
        const SDL_GPUTextureCreateInfo info{SDL_GPU_TEXTURETYPE_3D, SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER, side, side, side, 1, SDL_GPU_SAMPLECOUNT_1, 0};
        if (!(grades_[k] = SDL_CreateGPUTexture(device, &info))) fail("the grade");
        const SDL_GPUTextureTransferInfo part{from, k * bytes, side, side};
        SDL_GPUTextureRegion all{};
        all.texture = grades_[k], all.w = all.h = all.d = side;
        SDL_UploadToGPUTexture(copy, &part, &all, false);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, from);
}

LevelRenderer::LevelRenderer(gr::GpuContext& gpu, const std::filesystem::path& folder, SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, bool foveated, bool live, const ShadowOptions& with)
    : shadows(with), gpu_(gpu), live_(live) {
    // The textures all levels share: env/global, beside env/production (the add-ons' levels are a folder deeper).
    std::filesystem::path global;
    for (std::filesystem::path up = std::filesystem::absolute(folder); up.has_relative_path() && global.empty(); up = up.parent_path())
        if (std::filesystem::exists(up / "global/world/global_textures_headers.all.bin")) global = up / "global/world";
    if (global.empty()) throw std::runtime_error("no global/world above " + folder.string());
    Level level = load_level(folder);
    if (live) add_spares(level);
    else spares_from_ = level.placements.size();
    materials_ = load_materials(folder);
    const Materials& mats = materials_;
    own_ = load_textures(folder / "renderable/level_texture_headers.all.bin", folder / "renderable/level_textures.all.pak");
    shared_ = load_textures(global / "global_textures_headers.all.bin", global / "global_textures.all.pak");

    // What is drawn, by material and mesh.
    struct Placed { int material, model, group, renderable; float from, to; const Placement* place; };
    for (const Placement& p : level.placements) {
        Place at{p.first, p.count, {}, 0, !live, {}, {}};
        at.cull = uint8_t(p.cull), at.emits = p.emits;
        for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) at.rows[a * 4 + k] = p.transform[k * 4 + a];
        if (live) places_by_first_.emplace(p.first, int(places_.size()));
        places_.push_back(at);
    }
    std::vector<Placed> placed;
    std::vector<char> needed(level.submeshes.size());
    auto drawable = [&](int renderable) {
        const Renderable& r = level.renderables[size_t(renderable)];
        return r.model_source == 0 && r.model >= 0 && r.material >= 0 && !level.submeshes[size_t(r.model)].data.empty();
    };
    auto family = [&](int renderable) { return mats.shaders[size_t(mats.materials[size_t(level.renderables[size_t(renderable)].material)].shader)].family; };
    for (const Placement& p : level.placements) {
        if ((p.cull & 4) && !live) continue; // not rendered
        const Chain c = chain(level, p.first, p.count, [&](int k) { const int f = drawable(k) ? family(k) : 0; return f == 17 || f == 61 || f == 60 || f == 22; }); // environment surfaces, small lamps' light on theirs, and what lies there of the dead: hair, and how a body looks from afar
        const auto& t = p.transform;
        const int group = int(groups_.size());
        for (const Submesh* s : c.heads) {
            const float x = (s->min[0] + s->max[0]) / 2, y = (s->min[1] + s->max[1]) / 2, z = (s->min[2] + s->max[2]) / 2;
            places_[size_t(&p - level.placements.data())].groups.push_back(int(groups_.size()));
            groups_.push_back({t[0] * x + t[4] * y + t[8] * z + t[12], t[1] * x + t[5] * y + t[9] * z + t[13], t[2] * x + t[6] * y + t[10] * z + t[14]});
            group_middles_.push_back({x, y, z});
        }
        for (const Chosen& q : c.parts) {
            const Renderable& r = level.renderables[size_t(q.renderable)];
            if (family(q.renderable) == 17 && only_dents(mats.shaders[size_t(mats.materials[size_t(r.material)].shader)].features)) continue; // (it would cover what it only bends the light of)
            placed.push_back({r.material, r.model, q.head < 0 ? -1 : group + q.head, q.renderable, q.from, q.to, &p});
            needed[size_t(r.model)] = 1;
        }
    }
    // Characters, which only the running game places: every skinned model there is.
    std::vector<int> skinned;
    if (live) for (size_t i = 0; i < level.renderables.size(); i++)
        if (drawable(int(i)) && !level.submeshes[size_t(level.renderables[i].model)].bones.empty() && family_of(family(int(i))))
            skinned.push_back(int(i)), needed[size_t(level.renderables[i].model)] = 1;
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
    for (const Placed& p : placed) if (Mesh& m = meshes[size_t(p.model)]; family(p.renderable) == 61 && m.normals.size() != m.positions.size()) // (it is not lit: it has none)
        m.normals.assign(m.positions.size(), {0, 1, 0}), m.sides.assign(m.positions.size(), 1);
    for (const int k : skinned) if (family(k) == 24) for (auto& c : meshes[size_t(level.renderables[size_t(k)].model)].colors) c[3] *= c[3]; // (its shader squares it)

    if (live) { // her hands: their joints, and her arms cut behind the wrist
        auto hers = [&](size_t i) { return !meshes[i].positions.empty() && level.submeshes[i].model.find("_FP\\") != std::string::npos; };
        const size_t count = meshes.size();
        for (size_t i = 0; i < count && !rig_.ready(); i++) if (hers(i) && HandRig::of_hands(meshes[i])) rig_.measure(meshes[i]);
        for (size_t i = 0; i < count && rig_.ready(); i++) if (hers(i) && HandRig::of_arms(meshes[i])) {
            Mesh closing, cut = rig_.cut(meshes[i], closing);
            if (cut.indices.empty() || closing.indices.empty()) continue;
            cut_of_[int(i)] = {int(meshes.size()), int(meshes.size() + 1)};
            meshes.push_back(std::move(cut)), meshes.push_back(std::move(closing));
        }
        for (size_t i = 0; i < count && rig_.ready(); i++) if (hers(i) && level.submeshes[i].model.find("SPACESUIT") != std::string::npos && level.submeshes[i].name.find("GLOVE") != std::string::npos) { // a suit's gloves, and no arm in them
            Mesh closing = rig_.close(meshes[i]);
            if (closing.indices.empty()) continue;
            cut_of_[int(i)] = {int(i), int(meshes.size())};
            meshes.push_back(std::move(closing));
        }
    }
    if (live) find_watch(level, meshes);
    // The buttons for a finger: what moves of each is cut out of its model, to be a part of its own.
    std::map<int, std::pair<int, const ButtonShape*>> cut_buttons; // a mesh -> what was cut out of it
    for (size_t i = 0, count = std::min(meshes.size(), level.submeshes.size()); i < count; i++) for (const ButtonShape& b : kButtons) {
        if (meshes[i].positions.empty() || level.submeshes[i].model.find(b.model) == std::string::npos) continue;
        Mesh& m = meshes[i];
        const auto of = [&](uint16_t v) {
            if (const auto& p = m.positions[v]; b.high.x > b.low.x) return p[0] > b.low.x && p[0] < b.high.x && p[1] > b.low.y && p[1] < b.high.y && p[2] > b.low.z && p[2] < b.high.z;
            const gr::Vec3 d = gr::Vec3{m.positions[v][0], m.positions[v][1], m.positions[v][2]} - b.at;
            const float off = gr::dot(d, b.out);
            return off < 0.002f && off > -b.deep && gr::length(d - b.out * off) < std::max(b.radius, b.cut);
        };
        std::vector<uint16_t> rest, moves;
        for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
            std::vector<uint16_t>& to = of(m.indices[t]) && of(m.indices[t + 1]) && of(m.indices[t + 2]) ? moves : rest;
            to.insert(to.end(), m.indices.begin() + ptrdiff_t(t), m.indices.begin() + ptrdiff_t(t + 3));
        }
        if (moves.size() < 3 * b.least || (b.whole && !rest.empty())) continue; // (a farther shape of it, without a button of its own)
        Mesh button = m;
        button.indices = std::move(moves), m.indices = std::move(rest);
        cut_buttons[int(i)] = {int(meshes.size()), &b};
        meshes.push_back(std::move(button));
        break;
    }
    std::vector<Vertex> vertices;
    std::vector<Uint32> indices;
    std::vector<Skin> skins;
    geometry_.resize(meshes.size());
    // (skinned ones first: then their vertices and their bones have the same numbers)
    for (size_t n = 0; n < meshes.size() * 2; n++) {
        const size_t i = n % meshes.size();
        const Mesh& m = meshes[i];
        const bool bent = !m.bones.empty() && m.bones.size() == m.positions.size() && m.weights.size() == m.bones.size();
        if (bent != (n < meshes.size())) continue;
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
            auto share = [](float x) { return uint16_t(std::lround(std::clamp(x, 0.0f, 1.0f) * 65535)); };
            const std::array<float, 2> at = m.lightmap.size() == m.positions.size() ? m.lightmap[v] : std::array<float, 2>{};
            if (m.tangents.size() == m.positions.size()) t = gr::normalize({m.tangents[v][0], m.tangents[v][1], m.tangents[v][2]});
            vertices.push_back({{p[0], p[1], p[2]}, {packed(n.x), packed(n.y), packed(n.z), 0}, {packed(t.x), packed(t.y), packed(t.z), packed(side)}, {m.uvs[v][0], m.uvs[v][1]}, {byte(c[0]), byte(c[1]), byte(c[2]), byte(c[3])}, {share(at[0]), share(at[1])}});
            low = {std::min(low.x, p[0]), std::min(low.y, p[1]), std::min(low.z, p[2])};
            high = {std::max(high.x, p[0]), std::max(high.y, p[1]), std::max(high.z, p[2])};
        }
        if (bent) for (size_t v = 0; v < m.bones.size(); v++) skins.push_back({m.bones[v], m.weights[v]});
        indices.insert(indices.end(), m.indices.begin(), m.indices.end());
        g.skinned = bent;
        if (bent && live) bone_balls_[int(i)] = bone_balls(m);
        if (bent && HandRig::of_hands(m)) {
            of_hands_.resize(geometry_.size()), of_hands_[i] = 1;
        }
        g.center = (low + high) * 0.5f;
        g.half = (high - low) * 0.5f;
        g.radius = gr::length(g.half);
        g.ready = true;
    }

    gr::Uploader up(gpu.device());
    vertices_ = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, vertices.data(), Uint32(vertices.size() * sizeof(Vertex)));
    indices_ = up.buffer(SDL_GPU_BUFFERUSAGE_INDEX, indices.data(), Uint32(indices.size() * 4));
    if (live && !skins.empty()) skin_ = up.buffer(SDL_GPU_BUFFERUSAGE_VERTEX, skins.data(), Uint32(skins.size() * sizeof(Skin)));
    const Uint32 flat = 0xFFFF8080u;
    flat_ = up.texture_rgba(1, 1, &flat, false);
    load_grades();
    load_gobos(up);
    Rooms rooms = load_rooms(folder, level.placements.size(), own_);
    measure_rooms(rooms, load_occluders(folder), level.placements);
    load_cubes(up, rooms);
    const Bounce bounce = load_bounce(folder, level);
    if (!bounce.slices.empty()) bounce_ = std::make_unique<BounceLight>(gpu, bounce);

    std::vector<float> spread[3];
    std::map<std::array<int, 3>, int> cell_at;
    for (const Placed& p : placed) {
        const Geometry& g = geometry_[size_t(p.model)];
        if (!g.ready) continue;
        const auto& t = p.place->transform;
        Part part;
        for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) part.instance.rows[a * 4 + k] = t[k * 4 + a];
        set_constants(part.instance, p.place->constants.data()), part.instance.emits = packed(p.place->emits);
        part.instance.room = rooms.of[size_t(p.place - level.placements.data())];
        if (bounce_ && !meshes[size_t(p.model)].lightmap.empty()) part.instance.lightmap = BounceLight::place(bounce.of[size_t(p.place - level.placements.data())]);
        part.geometry = p.model; part.renderable = p.renderable; part.place = int(p.place - level.placements.data());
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
        const int s = surface(up, p.material);
        if (batches_.empty() || batches_.back().geometry != p.model || batches_.back().surface != s) batches_.push_back({p.model, s, parts_.size(), 0});
        batches_.back().count++;
        batch_surface_.push_back(s);
        places_[size_t(part.place)].parts.push_back(int(parts_.size()));
        if (live) {
            const std::string& of = level.submeshes[size_t(p.model)].model;
            const bool pad = of.find("KEYPAD_NEW") != std::string::npos;
            const auto shows = [&](const char* film) { const auto& all = mats.materials[size_t(p.material)].textures; return std::any_of(all.begin(), all.end(), [&](const TextureRef& t) { const TexturePack& pack = t.source ? shared_ : own_; return t.index >= 0 && size_t(t.index) < pack.textures.size() && pack.textures[size_t(t.index)].name.find(film) != std::string::npos; }); };
            if (pad ? shows("screen_anim_int_01") : of.find("TERMINAL") != std::string::npos && shows("screen_anim"))
                (pad ? keypads_ : screens_).push_back({int(parts_.size()), meshes[size_t(p.model)].positions, meshes[size_t(p.model)].uvs, meshes[size_t(p.model)].indices});
        }
        if (live) parts_of_.emplace(p.renderable, int(parts_.size()));
        parts_.push_back(part);
        spread[0].push_back(part.center.x); spread[1].push_back(part.center.y); spread[2].push_back(part.center.z);
    }
    for (size_t i = 0, count = parts_.size(); i < count; i++) if (const auto cut = cut_buttons.find(parts_[i].geometry); cut != cut_buttons.end()) {
        Part part = parts_[i];
        const ButtonShape& b = *cut->second.second;
        const float* r = part.instance.rows;
        const auto way = [&](const gr::Vec3& v) { return gr::Vec3{r[0] * v.x + r[1] * v.y + r[2] * v.z, r[4] * v.x + r[5] * v.y + r[6] * v.z, r[8] * v.x + r[9] * v.y + r[10] * v.z}; };
        part.geometry = cut->second.first;
        const gr::Vec3 at = way(b.at) + gr::Vec3{r[3], r[7], r[11]};
        const auto same = std::find_if(buttons_.begin(), buttons_.end(), [&](const Button& o) { return (b.whole || b.high.x > b.low.x) && o.place == part.place && gr::length(o.at - at) < 0.001f; });
        part.button = int(same - buttons_.begin());
        put(part);
        if (same == buttons_.end()) buttons_.push_back({part.place, at, gr::normalize(way(b.out)), b.radius});
        const int s = batch_surface_[i];
        batches_.push_back({part.geometry, s, parts_.size(), 1});
        batch_surface_.push_back(s);
        places_[size_t(part.place)].parts.push_back(int(parts_.size()));
        if (live) parts_of_.emplace(part.renderable, int(parts_.size()));
        parts_.push_back(part);
    }
    if (live) {
        figure_surfaces_.assign(level.renderables.size(), -1);
        if (skin_) for (const int k : skinned) if (const Renderable& x = level.renderables[size_t(k)]; geometry_[size_t(x.model)].skinned) figure_surfaces_[size_t(k)] = surface(up, x.material);
        if (const auto any = std::find_if(figure_surfaces_.begin(), figure_surfaces_.end(), [](int s) { return s >= 0; }); any != figure_surfaces_.end() && !cut_of_.empty()) {
            Surface black = surfaces_[size_t(*any)];
            std::fill_n(black.tint, 3, 0.0f), std::fill_n(black.shine, 4, 0.0f), std::fill_n(black.emission, 4, 0.0f), std::fill_n(black.flags, 4, 0u);
            black.kind = Solid, black.two_sided = true;
            black_ = int(surfaces_.size()), surfaces_.push_back(black);
        }
    }
    if (parts_.empty()) throw std::runtime_error("a level with nothing to draw");
    keep_solid(meshes);
    find_housings(level, meshes);
    find_particles(up, level);
    find_haze(up, level);
    find_planets(up, level);
    if (live) flare_ = find_flare(folder);
    if (live) find_helmets(up, level);
    if (bounce_) for (Place& p : places_) { // what is in no lightmap: one texel for all its parts
        int loose = 0;
        gr::Vec3 middle{};
        for (const int k : p.parts) if (parts_[size_t(k)].instance.lightmap[2] < 0) middle = middle + parts_[size_t(k)].center, loose++;
        if (!loose) continue;
        p.loose = true;
        const std::array<float, 4> at = bounce_->thing(middle * (1.0f / float(loose)));
        for (const int k : p.parts) if (parts_[size_t(k)].instance.lightmap[2] < 0) parts_[size_t(k)].instance.lightmap = at;
    }
    if (!up.submit()) fail("upload");

    // The grid covers where the level is, a few far things left out.
    float low[3], high[3];
    for (size_t a = 0; a < 3; a++) {
        std::sort(spread[a].begin(), spread[a].end());
        low[a] = spread[a][spread[a].size() / 200] - 6;
        high[a] = spread[a][spread[a].size() - 1 - spread[a].size() / 200] + 6;
    }
    maps_ = std::make_unique<ShadowMaps>(gpu);
    if (!live) for (const Light& l : level_lights(level, mats)) lit_.push_back({lit_.size() + 1, l});
    else for (const Placement& p : level.placements) { // (the torch's light waits at the origin)
        if (p.count <= 0 || (p.cull & 4) || p.transform[12] != 0 || p.transform[13] != 0 || p.transform[14] != 0) continue;
        const Renderable& r = level.renderables[size_t(p.first)];
        if (r.material < 0 || mats.shaders[size_t(mats.materials[size_t(r.material)].shader)].family != 27) continue;
        if (const Light l = make_light(p.transform, p.constants.data(), &mats.materials[size_t(r.material)]); l.type == Light::Spot && l.features & Light::Shadow) torch_first_ = p.first, torch_light_ = l;
    }
    make_grid({low[0], low[1], low[2]}, {high[0], high[1], high[2]});

    const Uint32 bytes = Uint32((parts_.size() + (live ? kMostFigureParts : 0)) * sizeof(Instance));
    const SDL_GPUBufferCreateInfo bi{SDL_GPU_BUFFERUSAGE_VERTEX, bytes, 0};
    const SDL_GPUTransferBufferCreateInfo ti{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0};
    instances_ = SDL_CreateGPUBuffer(gpu.device(), &bi);
    staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &ti);
    if (skin_) {
        const SDL_GPUBufferCreateInfo b{SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, kMostBones * 2 * 48, 0}; // (this frame's, then the last one's)
        const SDL_GPUTransferBufferCreateInfo t{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, kMostBones * 2 * 48, 0};
        bones_ = SDL_CreateGPUBuffer(gpu.device(), &b);
        bone_staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &t);
        if (!bones_ || !bone_staging_) fail("buffers");
    }
    if (live) {
        const SDL_GPUBufferCreateInfo b{SDL_GPU_BUFFERUSAGE_VERTEX, kMostMovers * Uint32(sizeof(Mover)), 0};
        const SDL_GPUTransferBufferCreateInfo t{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, b.size, 0};
        movers_ = SDL_CreateGPUBuffer(gpu.device(), &b);
        mover_staging_ = SDL_CreateGPUTransferBuffer(gpu.device(), &t);
        if (!movers_ || !mover_staging_) fail("buffers");
    }
    if (!vertices_ || !indices_ || !instances_ || !staging_) fail("buffers");
    make_shadow_pipelines();
    make_pipelines(color, depth, samples, views, foveated);
    char text[300];
    std::snprintf(text, sizeof text, "%zu parts in %zu batches, %zu surfaces, %zu textures, %.1fM vertices, %.1fM triangles", parts_.size(), batches_.size(), surfaces_.size(),
                  textures_.size(), double(vertices.size()) / 1e6, double(indices.size()) / 3e6);
    summary_ = text + summary_ + "; " + std::to_string(occluders_.size()) + " occluder triangles, " + std::to_string(groups_.size()) + " models with LODs; " + std::to_string(blocks_) + " of " + std::to_string(textures_.size()) + " textures in blocks" + (bounce_ ? "; " + bounce_->summary() : "");
    find_card_slots(level);
    find_loose(level); find_levers(level), find_generators(level), find_ladders(level), find_vents(level);
    if (!live) return;
    for (size_t i = 0; i < mats.materials.size(); i++) material_at_.try_emplace(key(uint32_t(mats.materials[i].shader), mats.materials[i].at.data()), int(i));
    summary_ += ", " + std::to_string(skinned.size()) + " skinned parts of " + std::to_string(skins.size() / 1000) + "k vertices";
    for (Submesh& s : level.submeshes) s.data = {};
    level.placements = {};
    level_ = std::move(level);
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

// A script gives parts of the level other materials: a screen that comes on, a lamp that goes out.
void LevelRenderer::swap_parts(const LivePart* parts, uint32_t count) {
    std::unique_ptr<gr::Uploader> up;
    for (uint32_t i = 0; i < count; i++) {
        const LivePart& p = parts[i];
        if (p.part >= level_.renderables.size()) continue;
        const int first = level_.renderables[p.part].material;
        if (first < 0) continue;
        const Material& was = materials_.materials[size_t(first)];
        int material = first;
        if (key(uint32_t(was.shader), was.at.data()) != key(p.shader, p.at)) {
            const auto it = material_at_.find(key(p.shader, p.at));
            if (it == material_at_.end()) { std::printf("part %u: a material that is not the level's\n", p.part); continue; }
            material = it->second;
        }
        const auto [from, to] = parts_of_.equal_range(int(p.part));
        const bool figure = figure_surfaces_[p.part] >= 0;
        if (from == to && !figure) continue; // (not drawn)
        const bool same = material == first;
        if (same && !figure && std::none_of(from, to, [&](const auto& k) { return parts_[size_t(k.second)].other >= 0; })) continue;
        const int family = materials_.shaders[size_t(materials_.materials[size_t(material)].shader)].family;
        if (figure ? !family_of(family) : family != 17) { std::printf("part %u: a material of family %d, not drawn\n", p.part, family); continue; }
        if (!up) up = std::make_unique<gr::Uploader>(gpu_.device());
        const int s = surface(*up, material);
        if (figure) figure_surfaces_[p.part] = s;
        for (auto k = from; k != to; ++k) parts_[size_t(k->second)].other = same ? -1 : s;
    }
    if (!up) return;
    if (!up->submit()) fail("upload");
    others_.clear();
    for (size_t i = 0; i < parts_.size(); i++) if (parts_[i].other >= 0) others_.push_back(int(i));
    live_stats_.swapped = others_.size();
}

// The emergency phones' slot is where their mesh has it; a card by none of them is in a console's, as the game puts it there.
void LevelRenderer::find_card_slots(const Level& level) {
    struct One { int place; gr::Vec3 x, y, z, at; };
    std::vector<One> phones, cards;
    of_phone_.assign(level.placements.size(), false);
    for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0 || places_[i].parts.empty()) continue;
        const std::string& name = level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model;
        of_phone_[i] = name.find("SAVEGAME_ASSET") != std::string::npos;
        const bool phone = p.count == 12 && of_phone_[i];
        if (!phone && name.find("DATA_CARD\\BASE") == std::string::npos) continue;
        const auto& t = p.transform;
        (phone ? phones : cards).push_back({int(i), {t[0], t[1], t[2]}, {t[4], t[5], t[6]}, {t[8], t[9], t[10]}, {t[12], t[13], t[14]}});
    }
    auto point = [](const One& o, float x, float y, float z) { return o.at + o.x * x + o.y * y + o.z * z; };
    for (const One& p : phones) card_slots_.push_back({{}, point(p, 1.5985f, -0.0225f, -0.085f), p.x, p.y, p.z, true});
    for (const One& c : cards) {
        const gr::Vec3 mouth = point(c, -0.002f, 0.042f, -0.025f); // (its blade is a little above the slot there, unseen)
        CardSlot* of = nullptr;
        for (CardSlot& s : card_slots_) if (gr::length(s.at - mouth) < 0.3f) of = &s;
        if (!of) card_slots_.push_back({{}, mouth, c.z, c.x, c.y, false}), of = &card_slots_.back();
        of->cards.push_back(c.place);
    }
    std::erase_if(card_slots_, [](const CardSlot& s) { return s.cards.empty(); });
}

bool LevelRenderer::box_of(const std::vector<int>& places, gr::Vec3& low, gr::Vec3& high) const {
    const float* r = places_[size_t(places[0])].rows;
    gr::Vec3 axes[3];
    low = {1e9f, 1e9f, 1e9f}, high = {-1e9f, -1e9f, -1e9f};
    for (int k = 0; k < 3; k++) axes[k] = gr::normalize({r[k], r[4 + k], r[8 + k]});
    const gr::Vec3 at{r[3], r[7], r[11]};
    for (const int place : places) for (const int k : places_[size_t(place)].parts) {
        const Part& p = parts_[size_t(k)];
        if (p.group >= 0 && p.from > 0) continue;
        for (int c = 0; c < 8; c++) {
            const gr::Vec3 d = p.center + p.half[0] * (c & 1 ? 1.0f : -1.0f) + p.half[1] * (c & 2 ? 1.0f : -1.0f) + p.half[2] * (c & 4 ? 1.0f : -1.0f) - at, q{gr::dot(axes[0], d), gr::dot(axes[1], d), gr::dot(axes[2], d)};
            low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)}, high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        }
    }
    return high.x > low.x;
}

// The generators in walls: the bar is a mesh of its own, made at its hinge; what else belongs to it is the nearest of each kind, by its size.
void LevelRenderer::find_generators(const Level& level) {
    struct Piece { int place; gr::Vec3 at; };
    std::vector<Piece> lamps, pilots, panels;
    const auto axis = [](const float* r, int k) { return gr::normalize({r[k], r[4 + k], r[8 + k]}); };
    for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0 || places_[i].parts.empty()) continue;
        const std::string& model = level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model;
        const bool lever = model.find("LEVER_2\\LEVER_2_DISPLAY") != std::string::npos, panel = model.find("CUTTINGPANEL") != std::string::npos;
        gr::Vec3 low, high;
        if ((!lever && model.find("WALL_GENERATOR\\WALL_GENERATOR_DISPLAY") == std::string::npos && model.find("POWER_GENERATOR_CONTROL_DISPLAY") == std::string::npos && !panel) || !box_of({int(i)}, low, high)) continue;
        const float* r = places_[i].rows;
        const auto near = [](float a, float b) { return std::abs(a - b) < 0.002f; };
        const gr::Vec3 at{r[3], r[7], r[11]};
        if (panel) panels.push_back({int(i), at + axis(r, 0) * ((low.x + high.x) / 2) + axis(r, 1) * ((low.y + high.y) / 2) + axis(r, 2) * ((low.z + high.z) / 2)});
        else if (lever && near(low.x, -0.135f) && near(high.x, 0.011f)) generators_.push_back({int(i), at, gr::normalize({r[0], r[4], r[8]}) * -1.0f, gr::normalize({r[1], r[5], r[9]}) * -1.0f, gr::normalize({r[2], r[6], r[10]}) * -1.0f, {}});
        else if (!lever && near(high.x, 0.009f) && near(high.y, 0.012f)) lamps.push_back({int(i), at});
        else if (!lever && near(high.x, 0.006f) && near(high.y, 0.017f)) pilots.push_back({int(i), at});
    }
    for (Generator& g : generators_) {
        std::stable_sort(lamps.begin(), lamps.end(), [&](const Piece& a, const Piece& b) { return gr::length(a.at - g.hinge) < gr::length(b.at - g.hinge); });
        for (const Piece& l : lamps) if (gr::length(l.at - g.hinge) < 0.4f) g.lamps.push_back(l.place);
        for (const Piece& l : pilots) if (gr::length(l.at - g.hinge) < 0.4f) g.pilot = l.place, g.pilot_at = l.at;
        for (size_t k = 0; k < buttons_.size(); k++) if (gr::length(buttons_[k].at - g.hinge) < 0.4f) g.button = int(k);
    }
    // The same lever opens doors, once, and has nothing beside it. One that a panel is before, which has to be cut away, is not there until that is gone.
    std::erase_if(generators_, [](const Generator& g) { return !g.lamps.empty() && (g.lamps.size() != 3 || g.pilot < 0 || g.button < 0); });
    for (Generator& g : generators_) if (g.lamps.empty()) for (const Piece& c : panels) if (gr::length(c.at - g.hinge) < 0.3f && gr::dot(c.at - g.hinge, g.out) > -0.05f) g.behind.push_back(c.place), g.panel_at.push_back({places_[size_t(c.place)].rows[3], places_[size_t(c.place)].rows[7], places_[size_t(c.place)].rows[11]});
}

// The lockers for a space suit: a bar on two arms, which go through their own middle, its hinge. It is of two halves, side by side, one for the suit on either side: each is a lever of its own.
void LevelRenderer::find_levers(const Level& level) {
    for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0 || places_[i].parts.empty()) continue;
        if (level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model.find("SUITCUPBOARD_DISPLAY") == std::string::npos) continue;
        gr::Vec3 low, high;
        const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
        if (!box_of({int(i)}, low, high) || !near(low.y, -0.071f) || !near(high.y, 0.149f) || !near(high.x - low.x, 0.105f)) continue;
        const float* r = places_[i].rows;
        const gr::Vec3 at{r[3], r[7], r[11]};
        Pull* of = nullptr;
        for (Pull& l : levers_) if (gr::length(l.hinge - at) < 0.01f) of = &l;
        if (!of) levers_.push_back({{}, at, gr::normalize({r[0], r[4], r[8]}), gr::normalize({r[1], r[5], r[9]}), gr::normalize({r[2], r[6], r[10]}) * -1.0f}), of = &levers_.back();
        of->places.push_back(int(i)), of->middles.push_back((low.x + high.x) / 2);
        of_phone_[i] = true; // (as the phones: blue for a hand, never the game's orange)
    }
    // And their doors, one to either side of a lever: a shell with the hinge at its own place and two latches at its free edge, and what goes with it (panes, lamps).
    const auto of_locker = [&](size_t i) {
        const Placement& p = level.placements[i];
        return p.count > 0 && level.renderables[size_t(p.first)].model >= 0 && !places_[i].parts.empty() && level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model.find("SUITCUPBOARD_DISPLAY") != std::string::npos;
    };
    std::vector<int> pieces;
    if (!levers_.empty()) for (size_t i = 0; i < level.placements.size(); i++) if (of_locker(i)) pieces.push_back(int(i));
    std::set<int> shells;
    for (const int i : pieces) {
        gr::Vec3 low, high;
        if (!box_of({i}, low, high) || std::abs(low.y + 0.963f) > 0.02f || std::abs(high.y - 0.963f) > 0.02f || std::abs(high.x - low.x - 0.932f) > 0.02f) continue;
        const float* r = places_[size_t(i)].rows;
        Door d;
        d.places = {i}, d.hinge = {r[3], r[7], r[11]}, d.up = gr::normalize({r[1], r[5], r[9]}), d.in = gr::normalize({r[2], r[6], r[10]});
        d.along = gr::normalize({r[0], r[4], r[8]}) * (high.x > -low.x ? 1.0f : -1.0f);
        d.latch = d.along * (std::max(high.x, -low.x) - 0.055f) + d.in * (low.z + 0.03f);
        d.way = gr::dot(gr::cross(d.up, d.along), d.in) < 0 ? 1.0f : -1.0f;
        Pull* of = nullptr;
        for (Pull& l : levers_) if (gr::length(l.hinge - d.hinge) < 1.6f && (!of || gr::length(l.hinge - d.hinge) < gr::length(of->hinge - d.hinge))) of = &l;
        if (!of) continue;
        shells.insert(i), of->doors.push_back(int(doors_.size())), doors_.push_back(std::move(d));
    }
    for (Door& d : doors_) for (const int i : pieces) {
        gr::Vec3 low, high;
        if (shells.count(i) || !box_of({i}, low, high) || high.y - low.y > 1.8f) continue;
        const float* r = places_[size_t(i)].rows;
        gr::Vec3 middle{r[3], r[7], r[11]};
        const float c[3] = {(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2};
        for (int k = 0; k < 3; k++) middle = middle + gr::normalize({r[k], r[4 + k], r[8 + k]}) * c[k];
        middle = middle - d.hinge;
        const float x = gr::dot(middle, d.along), y = gr::dot(middle, d.up), z = gr::dot(middle, d.in);
        if (x > 0 && x < 0.9f && std::abs(y) < 0.2f && z > -0.62f && z < 0) d.places.push_back(i);
    }
    if (!doors_.empty()) for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0) continue;
        const std::string& model = level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model;
        if (model.find("SPACESUIT", model.rfind('\\') + 1) != model.npos && model.find("HELMETS\\") == model.npos) suits_.push_back(int(i));
    }
}

// The game's ladders are of a few pieces that are all alike: 0.54 m wide, a rung every 0.4 m, the first 0.18 m over a piece's lower end, in a plane 0.31 m behind its own middle. The one at the top
// has two rails that bend away over the floor there, which is 0.63 m over its lower end. Those without that one are none to climb, or a script's.
void LevelRenderer::find_ladders(const Level& level) {
    for (size_t i = 0; i < level.placements.size(); i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0 || places_[i].parts.empty()) continue;
        const std::string& model = level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model;
        gr::Vec3 low, high;
        if (model.find("LADDER") == std::string::npos || !box_of({int(i)}, low, high) || std::abs(low.x + 0.27f) > 0.02f || std::abs(high.x - 0.27f) > 0.02f || std::abs(high.z + 0.28f) > 0.02f || low.z > -0.32f) continue;
        const float* r = places_[i].rows;
        const gr::Vec3 side = gr::normalize({r[0], r[4], r[8]}), up = gr::normalize({r[1], r[5], r[9]}), out = gr::normalize({r[2], r[6], r[10]});
        if (up.y < 0.999f) continue;
        const gr::Vec3 at = gr::Vec3{r[3], r[7], r[11]} - out * 0.31f;
        Rungs* of = nullptr;
        for (Rungs& l : ladders_) if (std::hypot(l.at.x - at.x, l.at.z - at.z) < 0.04f && gr::dot(l.out, out) > 0.99f) of = &l;
        if (!of) ladders_.push_back({at, out, side, {}, -1e9f, {}}), of = &ladders_.back();
        of->places.push_back(int(i));
        if (low.z < -0.5f) of->top = at.y + low.y + 0.63f;
        if (model.find("LADDER_END_FILLER") != std::string::npos) continue; // (it has none)
        for (float y = low.y + 0.1985f; y < (low.z < -0.5f ? low.y + 0.6f : high.y - 0.05f); y += 0.4f) of->up.push_back(at.y + y); // (their middles)
    }
    std::erase_if(ladders_, [](const Rungs& l) { return l.top < -1e8f || l.up.size() < 3; });
    for (Rungs& l : ladders_) {
        std::sort(l.up.begin(), l.up.end());
        l.up.erase(std::unique(l.up.begin(), l.up.end(), [](float a, float b) { return b - a < 0.2f; }), l.up.end());
    }
    if (!ladders_.empty()) std::printf("ladders: %zu\n", ladders_.size());
}

// An opening is shut by an iris: 25 blades about its middle, all turned the same way, their x out into the room. (Those that lie are of vents in floors.)
static_assert(sizeof(Vertex) == 36 && sizeof(Skin) == 8); // (LevelRenderer::kVertex, kSkin)
void LevelRenderer::find_vents(const Level& level) {
    struct Ring { gr::Vec3 sum, first, out; int blades; };
    std::vector<Ring> rings;
    for (const Placement& p : level.placements) {
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0) continue;
        if (level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model.find("\\IRIS\\IRIS_DISPLAY") == std::string::npos) continue;
        const auto& t = p.transform;
        const gr::Vec3 at{t[12], t[13], t[14]}, out = gr::normalize({t[0], t[1], t[2]});
        if (std::abs(out.y) > 0.05f) continue;
        Ring* of = nullptr;
        for (Ring& r : rings) if (gr::length(r.first - at) < 1.0f && std::abs(gr::dot(r.first - at, out)) < 0.05f && gr::dot(r.out, out) > 0.99f) of = &r;
        if (!of) rings.push_back({{}, at, out, 0}), of = &rings.back();
        of->sum = of->sum + at, of->blades++;
    }
    for (const Ring& r : rings) if (r.blades >= 20) vents_.push_back({r.sum * (1.0f / float(r.blades)), r.out});
    if (!vents_.empty()) std::printf("vents: %zu\n", vents_.size());
}

bool LevelRenderer::has_suit(const Door& d) const {
    for (const int i : suits_) if (const Place& p = places_[size_t(i)]; p.shown) {
        const gr::Vec3 at = gr::Vec3{p.rows[3], p.rows[7], p.rows[11]} - d.hinge;
        const float x = gr::dot(at, d.along), z = gr::dot(at, d.in);
        if (x > 0.1f && x < 0.85f && z > -0.5f && z < 0.7f && std::abs(at.y) < 2) return true;
    }
    return false;
}

// What the game makes as it goes has no placement in the level's files: what she can take along (parts to make things of, first of all).
// A few of each kind are added for it, unseen until it says where one is. A kind is the row of surfaces of one model, up to its farther shapes.
void LevelRenderer::add_spares(Level& level) {
    constexpr int kScrap = 24, kOther = 8, kFlares = 16; // (three kinds of scrap lie in one place, one of them shown; the second level had 17 of one at once)
    spares_from_ = level.placements.size();
    const auto model = [&](size_t i) -> std::string_view { const int m = level.renderables[i].model; return m < 0 ? std::string_view{} : std::string_view(level.submeshes[size_t(m)].model); };
    std::map<int, int> placed; // the first one's model -> how many surfaces, of what the level does place
    for (const Placement& p : level.placements) if (p.count > 0) if (const int m = level.renderables[size_t(p.first)].model; m >= 0) placed.emplace(m, p.count);
    const auto chain = [&](size_t at, size_t end) { // the surfaces of one thing, of what it does not place
        size_t n = 1;
        for (int m = level.renderables[at].model; at + n < end && level.submeshes[size_t(m)].next_model >= 0 && level.renderables[at + n].model == level.submeshes[size_t(m)].next_model; n++) m = level.renderables[at + n].model;
        return n;
    };
    std::set<int> had;
    std::vector<Placement> spares;
    for (size_t i = 0, end; i < level.renderables.size(); i = end) {
        const std::string_view of = model(i);
        for (end = i + 1; end < level.renderables.size() && model(end) == of;) end++;
        if (of.find("_PROPS_\\INVENTORY\\") == of.npos && of.find("WEAPONS\\FLARE\\BASE") == of.npos && of.find("FLARE_VFX\\FLARE_DEBRIS") == of.npos) continue;
        for (size_t at = i; at < end;) {
            const Renderable& r = level.renderables[at];
            const auto as = placed.find(r.model);
            const size_t count = r.lod_count && size_t(r.lod_first) > at && size_t(r.lod_first) < end ? size_t(r.lod_first) - at : as != placed.end() ? std::min(size_t(as->second), end - at) : chain(at, end);
            if (!had.insert(r.model).second) break; // (the first of each are the ones it copies; later ones are placed)
            Placement p{};
            p.transform = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1000, 0, 1};
            p.first = int(at), p.count = int(count);
            spares.insert(spares.end(), size_t(of.find("SCRAP") != of.npos || of.find("FLARE_DEBRIS") != of.npos ? kScrap : of.find("WEAPONS\\FLARE") != of.npos ? kFlares : kOther), p);
            if (r.lod_count && size_t(r.lod_first) > at) break;
            at += count;
        }
    }
    level.placements.insert(level.placements.end(), spares.begin(), spares.end());
    std::printf("level: %zu spare places for what the game makes\n", spares.size());
}

int LevelRenderer::pickup_at(const gr::Vec3& at) {
    if (!live_) return -1;
    std::vector<int> found;
    std::string name;
    float nearest = 0.15f;
    const auto away = [&](const Place& p) { return gr::length(gr::Vec3{p.rows[3], p.rows[7], p.rows[11]} - at); };
    const auto named = [&](const Place& p) -> std::string {
        const int m = p.count > 0 ? level_.renderables[size_t(p.first)].model : -1;
        if (m < 0) return {};
        const std::string& whole = level_.submeshes[size_t(m)].model;
        return whole.substr(0, whole.rfind('\\'));
    };
    for (const Place& p : places_) if (p.shown && !p.parts.empty()) if (const float d = away(p); d < nearest) {
        const std::string n = named(p);
        if (n.find("_PROPS_\\INVENTORY\\") != n.npos || n.find("\\BASE_TP") != n.npos || n.find("\\PICKUPS\\") != n.npos) nearest = d, name = n;
    }
    if (name.empty()) return -1;
    for (size_t i = 0; i < places_.size(); i++) if (const Place& p = places_[i]; p.shown && !p.parts.empty() && away(p) < 0.2f && named(p) == name) found.push_back(int(i)); // (a flare is of two, a hand's width apart)
    return as_loose(found, name);
}

int LevelRenderer::held_flare() {
    std::vector<int> found;
    std::string name;
    for (size_t i = spares_from_; live_ && i < places_.size(); i++) {
        const Place& p = places_[i];
        const int m = p.owner && p.owner != kOurs && p.shown && !p.parts.empty() && p.count > 0 ? level_.renderables[size_t(p.first)].model : -1;
        if (m < 0) continue;
        const std::string& whole = level_.submeshes[size_t(m)].model;
        if (whole.find("WEAPONS\\FLARE\\BASE\\") != whole.npos) found.push_back(int(i)), name = whole.substr(0, whole.rfind('\\'));
    }
    return found.empty() ? -1 : as_loose(found, name);
}

std::vector<int> LevelRenderer::flares() const {
    std::vector<int> found;
    for (size_t i = spares_from_; live_ && i < places_.size(); i++) {
        const Place& p = places_[i];
        const int m = p.owner && p.owner != kOurs && p.shown && !p.parts.empty() && p.count > 0 ? level_.renderables[size_t(p.first)].model : -1;
        if (m >= 0 && level_.submeshes[size_t(m)].model.find("WEAPONS\\FLARE\\BASE_TP\\") != std::string::npos) found.push_back(int(i));
    }
    return found;
}

int LevelRenderer::one_of(const std::vector<int>& places) {
    if (places.empty()) return -1;
    const std::string& whole = level_.submeshes[size_t(level_.renderables[size_t(places_[size_t(places[0])].first)].model)].model;
    return as_loose(places, whole.substr(0, whole.rfind('\\')));
}

bool LevelRenderer::is_cap(int place) const {
    const Place& p = places_[size_t(place)];
    const int m = p.count > 0 ? level_.renderables[size_t(p.first)].model : -1;
    return m >= 0 && level_.submeshes[size_t(m)].name == "CAP";
}

int LevelRenderer::copy_of(int loose, bool cap) {
    std::vector<int> to;
    for (const int from : loose_[size_t(loose)].places) {
        if (!places_[size_t(from)].shown || (cap && !is_cap(from))) continue;
        size_t i = spares_from_;
        while (i < places_.size() && (places_[i].owner || places_[i].first != places_[size_t(from)].first || places_[i].count != places_[size_t(from)].count || places_[i].parts.size() != places_[size_t(from)].parts.size())) i++;
        if (i == places_.size()) { for (const int k : to) places_[size_t(k)].owner = 0, places_[size_t(k)].shown = false; return -1; }
        Place& p = places_[i];
        const Place& q = places_[size_t(from)];
        p.owner = kOurs, p.shown = p.known = true, std::copy_n(q.rows, 12, p.rows), p.emits = q.emits;
        for (size_t k = 0; k < p.parts.size(); k++) {
            Part& part = parts_[size_t(p.parts[k])];
            part.instance = parts_[size_t(q.parts[k])].instance;
            std::copy_n(p.rows, 12, part.instance.rows), put(part);
        }
        to.push_back(int(i));
    }
    if (cap) return to.empty() ? -1 : as_loose(to, "FLARE\\CAP");
    return one_of(to);
}

static gr::Vec3 nearest_on(const gr::Vec3& p, const gr::Vec3& a, const gr::Vec3& b, const gr::Vec3& c) { // of a triangle
    const auto on = [&](const gr::Vec3& u, const gr::Vec3& v) { const gr::Vec3 w = v - u; const float l = gr::dot(w, w); return u + w * (l > 0 ? std::clamp(gr::dot(p - u, w) / l, 0.0f, 1.0f) : 0.0f); };
    const gr::Vec3 n = gr::cross(b - a, c - a);
    if (const float l = gr::dot(n, n); l > 0) {
        const gr::Vec3 q = p - n * (gr::dot(p - a, n) / l);
        if (gr::dot(gr::cross(b - a, q - a), n) >= 0 && gr::dot(gr::cross(c - b, q - b), n) >= 0 && gr::dot(gr::cross(a - c, q - c), n) >= 0) return q;
    }
    gr::Vec3 best = on(a, b);
    for (const gr::Vec3& q : {on(b, c), on(c, a)}) if (gr::length(p - q) < gr::length(p - best)) best = q;
    return best;
}

void LevelRenderer::as_housing(Part& light) {
    light.instance.emits = light.under;
    for (int k = 0; k < 4; k++) light.instance.atlas[k] = float(k >= 2); // (its shader knows no part of a picture, and what stands there is 0)
}

// A small lamp's light on its own housing (CA_LIGHT_DECAL): the game takes the color of what is under it from the frame, which has none here.
// So that is found once: of the nearest solid surface, its picture's mean.
void LevelRenderer::find_housings(const Level& level, const std::vector<Mesh>& meshes) {
    std::map<std::pair<int, int>, Uint32> known; // by what gives the light and what is under it
    const auto out = [](const Part& p, const std::array<float, 3>& v) {
        const float* r = p.instance.rows;
        return gr::Vec3{r[0] * v[0] + r[1] * v[1] + r[2] * v[2] + r[3], r[4] * v[0] + r[5] * v[1] + r[6] * v[2] + r[7], r[8] * v[0] + r[9] * v[1] + r[10] * v[2] + r[11]};
    };
    for (size_t i = 0; i < parts_.size(); i++) if (surfaces_[size_t(batch_surface_[i])].flags[0] & Adds) {
        Part& light = parts_[i];
        light.under = 1u << 24; // (black: nothing under it, nothing to see)
        const Mesh& mesh = meshes[size_t(light.geometry)];
        std::vector<gr::Vec3> asks;
        for (size_t k = 0; k + 2 < mesh.indices.size() && asks.size() < 24; k += 3 * std::max<size_t>(mesh.indices.size() / 72, 1))
            asks.push_back((out(light, mesh.positions[mesh.indices[k]]) + out(light, mesh.positions[mesh.indices[k + 1]]) + out(light, mesh.positions[mesh.indices[k + 2]])) * (1.0f / 3));
        float nearest = 0.1f; // (farther is not under it)
        int on = -1;
        for (size_t j = 0; j < parts_.size(); j++) {
            const Part& p = parts_[j];
            if (surfaces_[size_t(batch_surface_[j])].kind == Blended || gr::length(p.center - light.center) > p.radius + light.radius) continue;
            const Mesh& under = meshes[size_t(p.geometry)];
            if (under.indices.size() > 60000) continue;
            std::vector<gr::Vec3> at;
            for (const auto& v : under.positions) at.push_back(out(p, v));
            float much = 0;
            for (const gr::Vec3& a : asks) {
                float best = 1;
                for (size_t k = 0; k + 2 < under.indices.size(); k += 3) best = std::min(best, gr::length(a - nearest_on(a, at[under.indices[k]], at[under.indices[k + 1]], at[under.indices[k + 2]])));
                if ((much += best / float(asks.size())) >= nearest) break;
            }
            if (much < nearest) nearest = much, on = int(j);
        }
        if (on < 0) continue;
        const Renderable& r = level.renderables[size_t(parts_[size_t(on)].renderable)];
        const auto [it, fresh] = known.try_emplace({light.renderable, r.material}, 0);
        if (fresh) {
            float mean[3]{1, 1, 1};
            const TextureRef* const t = materials_.texture(size_t(r.material), 1);
            if (const TexturePack& pack = t && t->source ? shared_ : own_; t) if (const Pixels px = decode_top(pack, pack.textures[size_t(t->index)]); !px.rgba.empty()) {
                double sum[3]{};
                for (size_t k = 0; k < px.rgba.size(); k += 4) for (size_t c = 0; c < 3; c++) sum[c] += double(px.rgba[k + c]) * px.rgba[k + c];
                for (size_t c = 0; c < 3; c++) mean[c] = float(sum[c] / (65025.0 * double(px.rgba.size() / 4)));
            }
            it->second = 1u << 24; // (known, be it black)
            const Surface& s = surfaces_[size_t(batch_surface_[size_t(on)])];
            for (size_t c = 0; c < 3; c++) it->second |= Uint32(std::lround(std::sqrt(std::clamp(mean[c] * s.tint[c], 0.0f, 1.0f)) * 255)) << (8 * c);
        }
        light.under = it->second, as_housing(light);
    }
}

bool LevelRenderer::not_yet_on(int renderable) const {
    const Renderable& r = level_.renderables[size_t(renderable)];
    if (r.model < 0 || r.model_source) return false;
    const Submesh& s = level_.submeshes[size_t(r.model)];
    if (s.model.find("RIPLEY_NAKED_FP") == std::string::npos) return false;
    const bool skin = r.material >= 0 && !r.material_source && materials_.shaders[size_t(materials_.materials[size_t(r.material)].shader)].family == 21;
    return s.name.starts_with("WATCH") || (s.name.starts_with("FP_ARMS") && !skin); // (what of her arms is not skin is that shadow)
}

int LevelRenderer::new_flare() {
    constexpr float kCap = 0.1158f; // metres from the flare's own place, along it (as the game has it in her hand)
    std::vector<int> to;
    for (const bool cap : {false, true}) for (size_t i = spares_from_; i < places_.size(); i++) {
        Place& p = places_[i];
        const int m = p.owner || p.parts.empty() || p.count <= 0 ? -1 : level_.renderables[size_t(p.first)].model;
        if (m < 0 || level_.submeshes[size_t(m)].model.find("WEAPONS\\FLARE\\BASE\\") == std::string::npos || is_cap(int(i)) != cap) continue;
        p.owner = kOurs, p.shown = p.known = true, p.emits = {};
        const float rows[12] = {1, 0, 0, 0, 0, 1, 0, -1000 + (cap ? kCap : 0), 0, 0, 1, 0};
        std::copy_n(rows, 12, p.rows);
        for (const int k : p.parts) {
            Part& part = parts_[size_t(k)];
            std::copy_n(rows, 12, part.instance.rows);
            for (int c = 0; c < 4; c++) part.instance.vertex_scale[c] = part.instance.diffuse_scale[c] = 1, part.instance.atlas[c] = float(c >= 2);
            part.instance.emits = 0, put(part);
        }
        to.push_back(int(i));
        break;
    }
    if (to.size() == 2) if (const int is = one_of(to); is >= 0) return is;
    for (const int k : to) places_[size_t(k)].owner = 0, places_[size_t(k)].shown = false;
    return -1;
}

void LevelRenderer::give_back(int loose) {
    if (loose < 0 || size_t(loose) >= loose_.size()) return; // (of a level that is gone)
    for (const int i : loose_[size_t(loose)].places) if (Place& p = places_[size_t(i)]; p.owner == kOurs) p.owner = 0, p.shown = false;
}

const LevelRenderer::Move* LevelRenderer::goes_along(float (&rows)[12]) const {
    constexpr float kAbout = 0.4f; // (of the flare's middle: its sparks begin 11 cm from there)
    const Move* is = nullptr;
    float nearest = kAbout;
    for (const Move& m : along) if (const float d = gr::length(gr::Vec3{rows[3], rows[7], rows[11]} - m.at); d < nearest) nearest = d, is = &m;
    if (!is) return nullptr;
    float to[12];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) to[r * 4 + c] = is->by[r * 4] * rows[c] + is->by[r * 4 + 1] * rows[4 + c] + is->by[r * 4 + 2] * rows[8 + c] + (c == 3 ? is->by[r * 4 + 3] : 0);
    std::copy_n(to, 12, rows);
    return is;
}

// Those places as one thing for a hand.
int LevelRenderer::as_loose(const std::vector<int>& found, const std::string& name) {
    for (size_t i = 0; i < loose_.size(); i++) if (loose_[i].places == found) return int(i);
    Loose l{found, name, {}, {}, false};
    gr::Vec3 low, high;
    if (!box_of(found, low, high)) return -1;
    l.middle = (low + high) * 0.5f, l.half = (high - low) * 0.5f;
    if (std::max({l.half.x, l.half.y, l.half.z}) > 0.6f) return -1;
    loose_.push_back(std::move(l));
    return int(loose_.size()) - 1;
}

// By the game's own names for its props: those it made to be loose, and what else lies about on desks. Not what has a lamp in it, and not
// what is too large for a hand.
void LevelRenderer::find_loose(const Level& level) {
    static const char* const kinds[] = {"_PROPS_\\PHYSICS\\", "GENERIC\\MAG_", "GENERIC\\PDA_", "GENERIC\\CALCULATOR", "GENERIC\\CARDS_", "GENERIC\\BOX_TAPES", "HABITATION\\GAMEPAD", "HARMONICA", "GENERIC\\FILES"};
    static const char* const never[] = {"LAMP", "CHAIR", "BIN_", "SIGN_"};
    int before = -1;
    for (size_t i = 0; i < spares_from_; i++) {
        const Placement& p = level.placements[i];
        if (p.count <= 0 || level.renderables[size_t(p.first)].model < 0 || places_[i].parts.empty()) continue;
        const std::string& model = level.submeshes[size_t(level.renderables[size_t(p.first)].model)].model;
        const auto has = [&](const char* k) { return model.find(k) != std::string::npos; };
        if (std::none_of(std::begin(kinds), std::end(kinds), has) || std::any_of(std::begin(never), std::end(never), has)) continue;
        const auto& t = p.transform;
        const gr::Vec3 at{t[12], t[13], t[14]};
        const std::string name = model.substr(0, model.rfind('\\'));
        const bool lively = has("NODDINGBIRD");
        // Parts of the one before: at the same place, or (the bird's body, on its stand) just over it.
        if (before >= 0 && loose_.back().name == name) {
            const auto& o = level.placements[size_t(before)].transform;
            if (const float apart = gr::length(at - gr::Vec3{o[12], o[13], o[14]}); apart < 0.002f || (lively && apart < 0.25f)) { loose_.back().places.push_back(int(i)); continue; }
        }
        loose_.push_back({{int(i)}, name, {}, {}, lively}), before = int(i);
    }
    std::erase_if(loose_, [&](Loose& l) {
        gr::Vec3 low, high;
        box_of(l.places, low, high);
        l.middle = (low + high) * 0.5f, l.half = (high - low) * 0.5f;
        return !(l.half.x > 0) || std::max({l.half.x, l.half.y, l.half.z}) > 0.32f || l.half.x * l.half.y * l.half.z > 0.004f; // (32 litres)
    });
}

void LevelRenderer::light_up(const gr::Vec3* at) {
    const gr::Vec3 to = at ? *at : gr::Vec3{1e9f, 0, 0};
    if (!live_ || gr::length(to - lit_at_) < 0.01f) return; // (a level by itself keeps no names)
    lit_at_ = to;
    for (const int i : lit_up_) places_[size_t(i)].lit = false;
    lit_up_.clear();
    if (!at) return;
    // Those of the thing's own model whose place is next to its icon, and what else is right there (a cupboard's lamps); no wall, no beam, nothing that can be taken.
    const auto name = [&](const Place& p) -> std::string_view {
        const int m = p.count > 0 ? level_.renderables[size_t(p.first)].model : -1;
        if (m < 0) return {};
        const std::string_view whole = level_.submeshes[size_t(m)].model;
        return whole.substr(0, whole.rfind('\\'));
    };
    const auto away = [&](const Place& p) { return gr::length(gr::Vec3{p.rows[3], p.rows[7], p.rows[11]} - to); };
    const auto may = [&](const Place& p) {
        const std::string_view n = name(p);
        if (n.empty() || p.parts.empty() || !p.shown || n.starts_with("Global") || n.find("DECALS") != n.npos || n.find("LIGHT_VOLUME") != n.npos || n.find("\\WALL") != n.npos) return false;
        return std::all_of(p.parts.begin(), p.parts.end(), [&](int k) { return parts_[size_t(k)].radius < 1.2f; });
    };
    std::set<std::string_view> of;
    for (const Place& p : places_) if (away(p) < 0.3f && may(p)) of.insert(name(p));
    for (const Loose& l : loose_) of.erase(std::string_view(l.name));
    if (!of.empty()) for (size_t i = 0; i < places_.size(); i++) if (away(places_[i]) < 0.5f && of.contains(name(places_[i])) && may(places_[i])) places_[i].lit = true, lit_up_.push_back(int(i));
}

bool LevelRenderer::is_solid(const Part& p, size_t i) const {
    const Surface& s = surfaces_[size_t(batch_surface_[i])];
    return !(p.group >= 0 && p.from > 0) && (s.kind != Blended || s.flags[0] & Glass); // (its nearest shape; no print, no beam of light)
}

void LevelRenderer::keep_solid(const std::vector<Mesh>& meshes) {
    solids_.resize(geometry_.size());
    for (size_t i = 0; i < parts_.size(); i++) {
        const size_t of = size_t(parts_[i].geometry);
        const Geometry& g = geometry_[of];
        const Mesh& m = meshes[of];
        if (solids_[of].count || g.skinned || !is_solid(parts_[i], i)) continue;
        solids_[of] = {Uint32(solid_points_.size()), Uint32(solid_indices_.size()), Uint32(m.indices.size())};
        const auto to = [](float x, float middle, float half) { return half > 0 ? int16_t(std::lround(std::clamp((x - middle) / half, -1.0f, 1.0f) * 32767)) : int16_t(0); };
        for (const auto& p : m.positions) solid_points_.push_back({to(p[0], g.center.x, g.half.x), to(p[1], g.center.y, g.half.y), to(p[2], g.center.z, g.half.z)});
        solid_indices_.insert(solid_indices_.end(), m.indices.begin(), m.indices.end());
    }
    solid_points_.shrink_to_fit(), solid_indices_.shrink_to_fit();
}

std::vector<std::array<gr::Vec3, 3>> LevelRenderer::loose_solid(const Loose& thing) const {
    std::vector<std::array<gr::Vec3, 3>> out;
    const float* r = places_[size_t(thing.places[0])].rows;
    gr::Vec3 axes[3];
    for (int k = 0; k < 3; k++) axes[k] = gr::normalize({r[k], r[4 + k], r[8 + k]});
    const gr::Vec3 at = gr::Vec3{r[3], r[7], r[11]} + axes[0] * thing.middle.x + axes[1] * thing.middle.y + axes[2] * thing.middle.z;
    for (const int place : thing.places) for (const int k : places_[size_t(place)].parts) {
        const Part& p = parts_[size_t(k)];
        const Shape& s = solids_[size_t(p.geometry)];
        if (!s.count || !is_solid(p, size_t(k))) continue;
        for (Uint32 i = 0; i + 2 < s.count; i += 3) {
            std::array<gr::Vec3, 3> t;
            for (Uint32 c = 0; c < 3; c++) {
                const auto& q = solid_points_[s.point + solid_indices_[s.index + i + c]];
                const gr::Vec3 d = p.center + p.half[0] * (float(q[0]) / 32767) + p.half[1] * (float(q[1]) / 32767) + p.half[2] * (float(q[2]) / 32767) - at;
                t[c] = {gr::dot(axes[0], d), gr::dot(axes[1], d), gr::dot(axes[2], d)};
            }
            out.push_back(t);
        }
    }
    return out;
}

void LevelRenderer::solid_near(const gr::Vec3& at, float radius, std::vector<std::array<gr::Vec3, 3>>& out) const {
    for (size_t i = 0; i < parts_.size(); i++) {
        const Part& p = parts_[i];
        const gr::Vec3 d = at - p.center;
        const float reach = p.radius + radius;
        if (gr::dot(d, d) > reach * reach) continue;
        const Place& place = places_[size_t(p.place)];
        const Shape& s = solids_[size_t(p.geometry)];
        if (!s.count || place.taken || (live_ && !place.known) || !is_solid(p, i)) continue;
        // (a room that is out of sight is still there: known, though not shown)
        bool apart = false; // its box and the ball's, along the box's own ways
        for (const gr::Vec3& h : p.half) if (const float l = gr::length(h); l > 0 && std::abs(gr::dot(d, h)) > (l + radius) * l) apart = true;
        if (apart) continue;
        const std::array<int16_t, 3>* const points = &solid_points_[s.point];
        for (Uint32 k = 0; k + 2 < s.count; k += 3) {
            std::array<gr::Vec3, 3> t;
            for (Uint32 c = 0; c < 3; c++) {
                const auto& q = points[solid_indices_[s.index + k + c]];
                t[c] = p.center + p.half[0] * (float(q[0]) / 32767) + p.half[1] * (float(q[1]) / 32767) + p.half[2] * (float(q[2]) / 32767);
            }
            const auto off = [&](float gr::Vec3::*a) { return std::min({t[0].*a, t[1].*a, t[2].*a}) > at.*a + radius || std::max({t[0].*a, t[1].*a, t[2].*a}) < at.*a - radius; };
            if (!off(&gr::Vec3::x) && !off(&gr::Vec3::y) && !off(&gr::Vec3::z)) out.push_back(t);
        }
    }
}

std::pair<int, int> LevelRenderer::screen_film(const Screen& s) const {
    const Part& p = parts_[size_t(s.part)];
    const Surface& now = surfaces_[size_t(p.other >= 0 ? p.other : batch_surface_[size_t(s.part)])];
    for (const auto& [at, f] : films_) for (const SDL_GPUTexture* t : now.textures) if (t && t == f.shown) return at;
    return {0, -1};
}

void LevelRenderer::screen_triangles(const Screen& s, std::vector<ScreenTriangle>& out) const {
    out.clear();
    const float* const r = parts_[size_t(s.part)].instance.rows;
    for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
        ScreenTriangle t;
        for (size_t c = 0; c < 3; c++) {
            const auto& p = s.points[s.indices[i + c]];
            t.at[c] = {r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3], r[4] * p[0] + r[5] * p[1] + r[6] * p[2] + r[7], r[8] * p[0] + r[9] * p[1] + r[10] * p[2] + r[11]};
            t.uv[c] = s.uvs[s.indices[i + c]];
        }
        out.push_back(t);
    }
}

void LevelRenderer::film(int source, int index, int width, int height, const uint8_t* rgba) {
    const TexturePack& pack = source ? shared_ : own_;
    if (index < 0 || size_t(index) >= pack.textures.size()) return;
    const std::pair at{source, index};
    auto playing = films_.find(at);
    if (!rgba && playing == films_.end()) return;
    gr::Uploader up(gpu_.device());
    if (playing == films_.end()) {
        const auto [held, first] = held_.try_emplace(at, nullptr);
        if (first) held->second = texture(up, pack, pack.textures[size_t(index)]);
        playing = films_.emplace(at, Film{held->second, held->second, 0, 0, {}, 0}).first;
    }
    Film& f = playing->second;
    SDL_GPUTexture* now = f.own;
    if (rgba) {
        std::vector<Uint32> texels(size_t(width) * size_t(height));
        std::memcpy(texels.data(), rgba, texels.size() * 4);
        std::vector<Uint32> some;
        for (size_t y = 0; y < size_t(height); y += 4) for (size_t x = 0; x < size_t(width); x += 4) some.push_back(texels[y * size_t(width) + x]);
        size_t others = 0;
        for (size_t i = 0; i < some.size() && f.some.size() == some.size(); i++) for (int k = 0; k < 24; k += 8) if (std::abs(int(some[i] >> k & 255) - int(f.some[i] >> k & 255)) > 24) { others++; break; }
        if (f.some.size() != some.size() || others * 400 > some.size()) f.changed = SDL_GetTicksNS(); // (a page moves; a cursor alone does not count)
        f.some = std::move(some);
        if (f.width == width && f.height == height) up.update_rgba(now = f.shown, Uint32(width), Uint32(height), texels.data(), true, true);
        else if (!(now = up.texture_rgba(Uint32(width), Uint32(height), texels.data(), true))) fail("a film's picture");
        else textures_.push_back(now), f.width = width, f.height = height;
    }
    if (!up.submit()) fail("upload");
    if (now != f.shown) {
        for (Surface& s : surfaces_) for (SDL_GPUTexture*& t : s.textures) if (t == f.shown && t) t = now;
        if (f.shown != f.own) std::erase(textures_, f.shown), SDL_ReleaseGPUTexture(gpu_.device(), f.shown); // (once the frames that use it are done)
        held_[at] = f.shown = now;
    }
    if (!rgba) films_.erase(playing);
}

constexpr float kInHelmet = 0.4f; // how much of the light that goes round gets to the inside of a helmet that is worn: by eye, against the original, which darkens what lies deep
constexpr float kGlowing = 0.3f; // how much of the new frame the smoothing over time wants where our glow changes (more leaves edges rough, less a print)
constexpr Sint32 kGlows = 1 << 16; // added to an instance's room: it glows, as something to use; twice: to take (level.frag)
static Sint32 room_of(Sint32 room) { return room - ((room + kGlows / 2) & -kGlows); }

void LevelRenderer::follow(const LiveFrame& frame, const LiveLists& lists) {
    const auto [changed, removed, bones, parts, clouds, puffs] = lists;
    if (frame.parts) swap_parts(parts, frame.parts);
    posed_.assign(bones, bones + size_t(std::min(frame.bones, kMostBones)) * 12);
    game_bones_ = posed_.size();
    auto stir = [&](const Place& p) { if (p.shown && !(p.cull & 1)) for (const int k : p.parts) if (const Part& q = parts_[size_t(k)]; surfaces_[size_t(batch_surface_[size_t(k)])].kind != Blended) stirred_.push_back({q.center.x, q.center.y, q.center.z, q.radius}); };
    auto stir_figure = [&](const Figure& f) { if (!(f.object.hidden & ~LIVE_OWN) && (own_body || !f.own)) stirred_.push_back({f.object.rows[3], f.object.rows[7], f.object.rows[11], f.reach}); };
    auto leave = [&](uint64_t id) {
        live_lights_.erase(id), airs_.erase(id);
        if (const auto f = figures_.find(id); f != figures_.end()) { stir_figure(f->second); figures_.erase(f); live_stats_.figures--; return; }
        const auto it = owned_.find(id);
        if (it == owned_.end()) return;
        if (it->second < 0) live_stats_.strangers[-1 - it->second]--;
        else stir(places_[size_t(it->second)]), places_[size_t(it->second)].owner = 0, places_[size_t(it->second)].shown = false, live_stats_.followed--;
        owned_.erase(it);
    };
    clock_was_ = clock_, clock_ = frame.clock;
    steady_.tell(clock_);
    told_.assign(puffs, puffs + frame.puffs);
    for (uint32_t i = 0; i < frame.removed; i++) stop(removed[i]), hazes_.erase(removed[i]), planets_.erase(removed[i]), leave(removed[i]);
    for (uint32_t i = 0; i < frame.changed; i++) {
        LiveObject o = changed[i];
        if (follow_particles(o) || follow_haze(o) || follow_planet(o)) { leave(o.id); continue; }
        const bool glows = o.hidden & LIVE_GLOWS;
        o.hidden &= uint8_t(~LIVE_GLOWS); // (what is left: whether it is shown, and whose it is)
        if (o.type == 0) { // a light
            std::array<float, 16> t{};
            for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) t[k * 4 + a] = o.rows[a * 4 + k];
            if (o.hidden) live_lights_.erase(o.id), airs_.erase(o.id);
            else {
                const int m = o.first < level_.renderables.size() ? level_.renderables[o.first].material : -1;
                live_lights_[o.id] = {o.id, make_light(t, o.constants, m < 0 ? nullptr : &materials_.materials[size_t(m)]), int(o.first) == torch_first_, flare_.game.contains(int(o.first))};
                follow_air(o.id, live_lights_[o.id].light, o.first, o.count, o.constants);
            }
            continue;
        }
        if (o.type == 4) { // a character's part
            const auto was = figures_.find(o.id);
            if (was != figures_.end() && was->second.object.first == o.first && was->second.object.count == o.count) { stir_figure(was->second), was->second.object = o, was->second.own |= (o.hidden & LIVE_OWN) != 0; continue; }
            leave(o.id);
            Figure figure{o, {}};
            bool bare = false;
            bool hers = o.hidden & LIVE_OWN;
            if (o.first < level_.renderables.size() && level_.renderables[o.first].model >= 0) {
                const size_t model = size_t(level_.renderables[o.first].model);
                figure.hands = model < of_hands_.size() && of_hands_[model];
                hers |= level_.submeshes[model].model.find("_FP\\") != std::string::npos; // (as it is before the game says whose it is, too)
            }
            figure.own = hers;
            if (o.first < figure_surfaces_.size() && o.count <= figure_surfaces_.size() - o.first)
                for (const Chosen& c : chain(level_, int(o.first), o.count, [&](int k) { return figure_surfaces_[size_t(k)] >= 0; }).parts) {
                    const int model = level_.renderables[size_t(c.renderable)].model;
                    if (not_yet_on(c.renderable)) { bare = true; continue; } // (she puts it on with her clothes)
                    const Geometry& g = geometry_[size_t(model)];
                    figure.parts.push_back({model, c.renderable, c.head < 0 ? 0 : c.from, c.head < 0 ? 1e9f : c.to, (gr::length(g.center) + g.radius) * 1.3f}); // (limbs reach past the rest pose)
                    figure.reach = std::max(figure.reach, figure.parts.back().reach);
                }
            if (!figure.parts.empty() || bare) { figures_.emplace(o.id, std::move(figure)), live_stats_.figures++; continue; }
        } else if (figures_.contains(o.id)) leave(o.id); // (another in its place)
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
        const bool seen = p.owner == o.id && p.shown; // (else where it was is not where it was seen)
        p.owner = o.id;
        const bool moved = std::memcmp(p.rows, o.rows, sizeof p.rows) != 0, turned = p.shown == bool(o.hidden);
        if (moved || turned) stir(p); // (where it was)
        p.shown = p.known = !o.hidden;
        const bool jumped = std::hypot(p.rows[3] - o.rows[3], p.rows[7] - o.rows[7], p.rows[11] - o.rows[11]) > 1;
        if (moved && seen && !jumped) for (const int k : p.parts) {
            std::array<float, 12> was;
            std::copy_n(parts_[size_t(k)].instance.rows, 12, was.begin());
            rows_before_.try_emplace(k, was); // (the first since then counts)
        } else if (moved) for (const int k : p.parts) rows_before_.erase(k);
        std::memcpy(p.rows, o.rows, sizeof p.rows);
        if (Emits e; std::memcpy(&e, o.constants + LIVE_EMITS, sizeof e), e.flags) p.emits = e; // (a recording from before it was told has none)
        if (moved && jumped && size_t(it->second) >= spares_from_ && !p.parts.empty()) { // (made as the game goes: in the room of what is nearest to it)
            float nearest = 3;
            int room = -1;
            for (size_t k = 0; k < spares_from_; k++) {
                const Place& q = places_[k];
                if (q.parts.empty() || room_of(parts_[size_t(q.parts[0])].instance.room) < 0) continue;
                if (const float d = std::hypot(q.rows[3] - o.rows[3], q.rows[7] - o.rows[7], q.rows[11] - o.rows[11]); d < nearest) nearest = d, room = int(room_of(parts_[size_t(q.parts[0])].instance.room));
            }
            for (const int k : p.parts) parts_[size_t(k)].instance.room = decltype(parts_[0].instance.room)(room);
        }
        const Uint32 emits = packed(p.emits);
        for (const int k : p.parts) {
            Part& part = parts_[size_t(k)];
            set_constants(part.instance, o.constants), part.instance.emits = emits;
            if (part.under) as_housing(part);
            part.instance.room = room_of(part.instance.room) + (glows && !(cards && of_phone_[size_t(it->second)]) ? kGlows : 0);
            if (moved) std::memcpy(part.instance.rows, o.rows, sizeof o.rows), put(part);
        }
        if (moved || turned) stir(p);
        if (moved && bounce_ && p.loose && !p.parts.empty()) {
            const bool about_her = std::find(helmets_.begin(), helmets_.end(), it->second) != helmets_.end();
            const std::array<float, 4> at = bounce_->follow(uint64_t(it->second) << 1 | 1, parts_[size_t(p.parts[0])].center, false, about_her ? kInHelmet : 1);
            if (at[2] >= 0) for (const int k : p.parts) if (parts_[size_t(k)].instance.lightmap[0] == 0) parts_[size_t(k)].instance.lightmap = at;
        }
        if (moved) for (const int g : p.groups) {
            const gr::Vec3 m = group_middles_[size_t(g)];
            const float* r = p.rows;
            groups_[size_t(g)] = {r[0] * m.x + r[1] * m.y + r[2] * m.z + r[3], r[4] * m.x + r[5] * m.y + r[6] * m.z + r[7], r[8] * m.x + r[9] * m.y + r[10] * m.z + r[11]};
        }
    }
    for (uint32_t i = 0; i < frame.changed; i++) if (!(changed[i].hidden & ~(int(LIVE_OWN) | int(LIVE_GLOWS)))) note(changed[i]);
    for (auto& [id, e] : emitters_) e.first = e.count = 0, e.placed = false;
    for (uint32_t i = 0; i < frame.clouds; i++) if (const auto it = emitters_.find(clouds[i].id); it != emitters_.end() && clouds[i].first + clouds[i].count <= frame.puffs) it->second.first = clouds[i].first, it->second.count = clouds[i].count;
    for (auto& [id, e] : emitters_) if (!e.count && !e.puffs.empty()) end(e), e.puffs.clear();
}

constexpr float kCell = 2;
constexpr Sint32 kAround[3] = {48, 16, 48}; // the running game's grid, in cells: 96 by 32 by 96 m
constexpr Uint32 kMostLights = 1024, kMostListed = 1 << 17; // and what it holds

// A spot's beam: a cone, or (square) four sides; and the picture in it. `across` and `up` make -1 to 1 of it at one metre ahead.
void LevelRenderer::shape_beam(LightRecord& to, const Light& l) const {
    const bool square = l.features & Light::Square;
    const auto gobo = gobo_at_.find({l.gobo.source, l.gobo.index});
    const float narrow = l.outer / std::sqrt(std::max(1 - l.outer * l.outer, 1e-6f)), wide = square ? std::max(l.aspect, 0.001f) : 1.0f; // (1 / tan)
    for (size_t a = 0; a < 3; a++) to.across[a] = l.axis[0][a] * narrow / wide * (l.features & Light::GoboFlip ? -1.0f : 1.0f), to.up[a] = l.axis[1][a] * narrow;
    to.across[3] = l.gobo.index >= 0 && gobo != gobo_at_.end() ? gobo->second : 0; // (its place, and how much it lets through)
    to.up[3] = l.near;
    if (square) to.direction[3] += 1;
}

// A positive number in half precision, the next one up if it lies between two.
static Uint32 half_over(float x) {
    x = std::clamp(x, 6.2e-5f, 65000.0f);
    return ((std::bit_cast<Uint32>(x) + 0x1fff) >> 13) - (112u << 10);
}

void LevelRenderer::fill_grid(Grid& grid) const {
    const size_t most_here = size_t(culling.lamps); // in a cell: the brightest there
    grid.records.clear(), grid.balls.clear(), grid.entries.clear(), grid.lists.clear();
    grid.fullest = grid.cut = 0;
    for (const Lit& lit : lit_) {
        const Light& l = lit.light;
        const float most = std::max({l.color[0], l.color[1], l.color[2]}) * l.visibility;
        if (most <= 0 || l.end <= 0 || l.type < Light::Strip || l.type > Light::Spot) continue; // (off until a script lights it)
        const auto& line = l.axis[l.type == Light::Strip ? 0 : 2];
        const Uint32 id = Uint32(grid.records.size());
        const float reach = l.end + (l.type == Light::Strip ? l.outer : 0);
        grid.records.push_back({{l.position[0], l.position[1], l.position[2], reach},
                           {l.color[0] * l.visibility, l.color[1] * l.visibility, l.color[2] * l.visibility, std::min(l.begin, l.end)},
                           {line[0], line[1], line[2], float(l.type) + l.bounce * 0.1f}, // (bounce_patches.comp)
                           {l.outer, l.inner, l.features & Light::SoftDiffuse ? l.softness : 0.0f, l.features & Light::Specular ? l.gloss : 0.0f},
                           {l.defocus, l.end, 0, 0}, {}, {}});
        if (l.type == Light::Spot) shape_beam(grid.records.back(), l);
        if (const auto map = map_of_.find(lit.id); map != map_of_.end()) { // (off the surface by some of its map's texels)
            LightRecord& r = grid.records.back();
            const float across = std::min(std::hypot(r.across[0], r.across[1], r.across[2]), std::hypot(r.up[0], r.up[1], r.up[2]));
            r.more[2] = float(map->second), r.more[3] = 2 / std::max(across, 1e-3f) / ShadowMaps::side(map->second, shadows) * (shadows.filter ? 2.5f : 1.5f);
        }
        // The cosine to what is farthest from a spot's middle: a square one's corners.
        const float steep = l.outer > 0 ? (1 - l.outer * l.outer) / (l.outer * l.outer) : 0, wide = std::max(l.aspect, 0.001f);
        const float widest = l.features & Light::Square && l.outer > 0 ? 1 / std::sqrt(1 + steep * (1 + wide * wide)) : l.outer;
        // The ball that holds all it lights: a narrow spot's is about its beam's middle, not about the lamp.
        std::array<float, 4> ball{l.position[0], l.position[1], l.position[2], reach};
        if (l.type == Light::Spot && widest > 0) {
            const float along = widest > 0.7072f ? reach / (2 * widest) : reach * widest; // (through the lamp and the beam's rim; about the rim)
            ball[3] = widest > 0.7072f ? along : reach * std::sqrt(1 - widest * widest);
            for (size_t a = 0; a < 3; a++) ball[a] += line[a] * along;
        }
        grid.balls.push_back(ball);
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
                    float beside = 0;
                    for (size_t a = 0; a < 3; a++) {
                        const float lo = grid_[a] + float(at[a]) * kCell, d = std::max({lo - ball[a], ball[a] - lo - kCell, 0.0f});
                        beside += d * d;
                    }
                    if (beside >= ball[3] * ball[3]) continue;
                    if (l.type == Light::Spot && widest > 0) { // a cell its cone misses (the ball around the cell against it)
                        const float ball = kCell * 0.867f;
                        float along = 0, whole = 0;
                        for (size_t a = 0; a < 3; a++) {
                            const float v = grid_[a] + (float(at[a]) + 0.5f) * kCell - l.position[a];
                            along += v * line[a], whole += v * v;
                        }
                        if (widest * std::sqrt(std::max(whole - along * along, 0.0f)) - along * std::sqrt(std::max(1 - widest * widest, 0.0f)) > ball) continue;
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
        const size_t count = std::min(end - i, most_here);
        grid.fullest = std::max(grid.fullest, end - i);
        grid.cut += end - i > most_here;
        grid.table[cell * 2] = Uint32(grid.lists.size());
        grid.table[cell * 2 + 1] = Uint32(count);
        for (size_t k = 0; k < count; k++) {
            const Uint32 id = grid.entries[i + k][2];
            const std::array<float, 4>& b = grid.balls[id];
            grid.lists.push_back({std::bit_cast<Uint32>(b[0]), std::bit_cast<Uint32>(b[1]), std::bit_cast<Uint32>(b[2]), id << 16 | half_over(b[3])});
        }
        i = end;
    }
    if (grid.records.empty()) grid.records.push_back({});
    if (grid.lists.empty()) grid.lists.push_back({});
}

constexpr SDL_GPUBufferUsageFlags kLightsRead = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ; // (the light that goes round, too)

void LevelRenderer::make_grid(gr::Vec3 low, gr::Vec3 high) {
    if (live_) {
        std::copy_n(kAround, 3, grid_size_);
        const Uint32 sizes[3] = {kMostLights * Uint32(sizeof(LightRecord)), Uint32(kAround[0] * kAround[1] * kAround[2]) * 8, kMostListed * 16};
        SDL_GPUBuffer** const buffers[3] = {&lights_, &cells_, &lists_};
        for (int k = 0; k < 3; k++) {
            const SDL_GPUBufferCreateInfo info{kLightsRead, sizes[k], 0};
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
    // (Still lights, so each that is to have a map has it for good: LevelRenderer::prepare draws them all the first time.)
    float none[2][4][4] = {};
    plan_shadows({}, none, 0);
    Grid grid;
    fill_grid(grid);
    find_strips(grid);
    char text[200];
    std::snprintf(text, sizeof text, "; %zu of %zu lights lit, grid %d x %d x %d, at most %zu in a cell, %zu cells cut", grid.records.size(), lit_.size(), grid_size_[0], grid_size_[1],
                  grid_size_[2], grid.fullest, grid.cut);
    summary_ = text;
    gr::Uploader up(gpu_.device());
    lights_ = up.buffer(kLightsRead, grid.records.data(), Uint32(grid.records.size() * sizeof(LightRecord)));
    cells_ = up.buffer(kLightsRead, grid.table.data(), Uint32(grid.table.size() * 4));
    lists_ = up.buffer(kLightsRead, grid.lists.data(), Uint32(grid.lists.size() * 16));
    if (!up.submit() || !lights_ || !cells_ || !lists_) fail("the lights' grid");
}

void LevelRenderer::find_strips(const Grid& grid) {
    strips_.clear();
    for (const LightRecord& l : grid.records) if (l.place[3] > 0 && l.direction[3] < 1.5f) strips_.push_back({l.place[0], l.place[1], l.place[2], l.place[3] + 0.1f}); // (a little more: a button goes in under a finger)
}

void LevelRenderer::light_around(SDL_GPUCommandBuffer* cmd, gr::Vec3 eye) {
    const Uint64 began = SDL_GetTicksNS();
    const float at[3] = {eye.x, eye.y, eye.z};
    for (int a = 0; a < 3; a++) grid_[a] = (std::floor(at[a] / kCell) - float(kAround[a] / 2)) * kCell;
    grid_[3] = kCell;
    fill_grid(now_);
    if (now_.records.size() > kMostLights) now_.records.resize(kMostLights); // (lists that name one past these read zeros or another's)
    if (now_.lists.size() > kMostListed) now_.lists.resize(kMostListed);
    auto* const out = static_cast<Uint8*>(SDL_MapGPUTransferBuffer(gpu_.device(), light_staging_, true));
    if (!out) return;
    const struct { const void* from; size_t bytes; SDL_GPUBuffer* to; } parts[3] = {
        {now_.records.data(), now_.records.size() * sizeof(LightRecord), lights_}, {now_.table.data(), now_.table.size() * 4, cells_}, {now_.lists.data(), now_.lists.size() * 16, lists_}};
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

const LevelRenderer::Form LevelRenderer::kLean[kForms] = {
    {Normal | Dielectric | Dirt | DirtOver | Noise | Shaded | Coated | Mirrors, true},
    {Normal | Dielectric | Dirt | DirtOver | Noise | Shaded | Coated | Mirrors, false},
    {Dielectric | Dirt | DirtOver | Noise | Shaded | Coated | Mirrors, false},
};

constexpr Uint32 kInsideMay = Normal | Dielectric | MetalMask | Dirt | DirtOver | Noise | Shaded | Coated | Mirrors; // (what the suits' helmets are made of)

int LevelRenderer::form_of(const Surface& s, bool strips) const {
    if (s.kind != Solid) return -1;
    for (int k = std::min(culling.forms, kForms) - 1; k >= 0; k--) if (!(s.flags[0] & ~kLean[k].may) && (kLean[k].strips || !strips)) return k;
    return -1;
}

// SPIR-V with its specialization constants 0, 1.. set to these (SDL has no way to give them with a pipeline).
static std::vector<Uint32> with_constants(const unsigned char* code, size_t size, std::initializer_list<Uint32> values) {
    std::vector<Uint32> words(size / 4);
    std::memcpy(words.data(), code, size);
    std::vector<std::pair<Uint32, Uint32>> of; // the constant's name in there, its value
    size_t set = 0;
    for (size_t i = 5; i < words.size() && words[i] >> 16; i += words[i] >> 16) {
        const Uint32 what = words[i] & 0xFFFF;
        if (what == 71 && words[i + 2] == 1 && words[i + 3] < values.size()) of.push_back({words[i + 1], values.begin()[words[i + 3]]}); // (OpDecorate .. SpecId)
        else if (what == 50) for (const auto& [id, value] : of) if (words[i + 2] == id) words[i + 3] = value, set++;                      // (OpSpecConstant)
    }
    if (set != values.size()) fail("a shader's constants");
    return words;
}

void LevelRenderer::make_pipelines(SDL_GPUTextureFormat color, SDL_GPUTextureFormat depth, SDL_GPUSampleCount samples, int views, [[maybe_unused]] bool foveated) {
    made_ = {color, depth, views, foveated};
    auto shader = [&](const unsigned char* code, size_t size, bool vertex, Uint32 buffers) {
        SDL_GPUShader* s = gpu_.create_shader({code, size, "", "", "", ""}, vertex, vertex ? 0 : 13, vertex ? 1 : 2, buffers);
        if (!s) fail("a shader");
        return s;
    };
#define ISO_SHADER(name, vertex, buffers) (views > 1 ? shader(shaders::name##_multiview_spv, sizeof shaders::name##_multiview_spv, vertex, buffers) : shader(shaders::name##_spv, sizeof shaders::name##_spv, vertex, buffers))
    SDL_GPUShader *vs = ISO_SHADER(level_vert, true, 0), *bent = ISO_SHADER(level_vert_skinned, true, 1), *const fs[2][2] = {{ISO_SHADER(level_frag, false, 4), ISO_SHADER(level_frag_cutout, false, 4)}, {ISO_SHADER(level_frag_whole, false, 4), ISO_SHADER(level_frag_whole_cutout, false, 4)}};
#undef ISO_SHADER
    const SDL_GPUVertexBufferDescription buffers[3] = {{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}, {1, sizeof(Instance), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}, {2, sizeof(Skin), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}};
    const SDL_GPUVertexAttribute attributes[16] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},      {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, 12},
                                                  {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, 16}, {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 20},
                                                  {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 28}, {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
                                                  {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16},     {7, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 32},
                                                  {8, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 48},     {9, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 64},
                                                  {10, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 80},    {13, 1, SDL_GPU_VERTEXELEMENTFORMAT_INT2, 96},
                                                  {14, 0, SDL_GPU_VERTEXELEMENTFORMAT_USHORT2_NORM, 32}, {15, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 104},
                                                  {11, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, 0},     {12, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 4}};
    SDL_GPUShader* lean[kForms];
    for (int f = 0; f < kForms; f++) {
        const auto made = views > 1 ? with_constants(shaders::level_frag_multiview_spv, sizeof shaders::level_frag_multiview_spv, {kLean[f].may, kLean[f].strips, 0}) : with_constants(shaders::level_frag_spv, sizeof shaders::level_frag_spv, {kLean[f].may, kLean[f].strips, 0});
        lean[f] = shader(reinterpret_cast<const unsigned char*>(made.data()), made.size() * 4, false, 4);
    }
    const auto make = [&](SDL_GPUGraphicsPipeline*& to, SDL_GPUShader* of, int skinned, int k, int front) {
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
        info.vertex_shader = skinned ? bent : vs;
        info.fragment_shader = of;
        info.vertex_input_state = {buffers, skinned ? 3u : 2u, attributes, skinned ? 16u : 14u};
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
        to = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
        if (info.props) SDL_DestroyProperties(info.props);
        if (!to) fail("a pipeline");
    };
    for (int whole = 0; whole < 2; whole++) for (int skinned = 0; skinned < (skin_ ? 2 : 1); skinned++) for (int k = 0; k < Kinds; k++) for (int front = 0; front < 2; front++) make(pipelines_[whole][skinned][k][front], fs[whole][k == Cutout], skinned, k, front);
    for (int f = 0; f < kForms; f++) for (int front = 0; front < 2; front++) make(lean_[f][front], lean[f], 0, Solid, front);
    for (SDL_GPUShader* s : lean) SDL_ReleaseGPUShader(gpu_.device(), s);
    if (!suit_helmets_.empty()) {
        const std::initializer_list<Uint32> as = {kInsideMay, 1, 1};
        const auto made = views > 1 ? with_constants(shaders::level_frag_multiview_spv, sizeof shaders::level_frag_multiview_spv, as) : with_constants(shaders::level_frag_spv, sizeof shaders::level_frag_spv, as);
        SDL_GPUShader* const inside = shader(reinterpret_cast<const unsigned char*>(made.data()), made.size() * 4, false, 4);
        for (int front = 0; front < 2; front++) make(inside_[front], inside, 0, Solid, front);
        SDL_ReleaseGPUShader(gpu_.device(), inside);
    }
    { // what the lenses do not show: a depth nearer than all, and no colour
        SDL_GPUShader* const around = gr::Temporal::lenses_shader(gpu_, views);
        SDL_GPUShader* const nothing = gpu_.create_shader({shaders::nothing_frag_spv, sizeof shaders::nothing_frag_spv, "", "", "", ""}, false, 0, 0);
        if (!around || !nothing) fail("a shader");
        SDL_GPUColorTargetDescription target{};
        target.format = color, target.blend_state.enable_color_write_mask = true; // (none of it)
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = around, info.fragment_shader = nothing, info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.multisample_state.sample_count = samples;
        info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // (as the surfaces': another way round and the GPU's coarse depths would be of no use after it)
        info.target_info = {&target, 1, depth, true, 0, 0, 0};
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views > 1) info.props = SDL_CreateProperties(), SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views);
#endif
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN
        if (foveated && info.props) SDL_SetBooleanProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_FRAGMENT_DENSITY_MAP_BOOLEAN, true);
#endif
        hide_pipeline_ = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
        if (info.props) SDL_DestroyProperties(info.props);
        SDL_ReleaseGPUShader(gpu_.device(), around), SDL_ReleaseGPUShader(gpu_.device(), nothing);
        if (!hide_pipeline_) fail("a pipeline");
    }
    for (SDL_GPUShader* s : {vs, bent, fs[0][0], fs[0][1], fs[1][0], fs[1][1]}) SDL_ReleaseGPUShader(gpu_.device(), s);
    make_particle_pipeline(0, color, depth, samples, views, foveated);
    make_planet_pipelines(samples);
    if (live_ && !mover_pipelines_[0]) make_mover_pipelines(views);
}

std::vector<LevelRenderer::BoneBall> LevelRenderer::bone_balls(const Mesh& mesh) {
    std::map<int, std::array<gr::Vec3, 2>> boxes;
    const auto each = [&](auto&& of) {
        for (size_t v = 0; v < std::min({mesh.positions.size(), mesh.bones.size(), mesh.weights.size()}); v++) for (size_t k = 0; k < 4; k++)
            if (mesh.weights[v][k]) of(int(mesh.bones[v][k]), gr::Vec3{mesh.positions[v][0], mesh.positions[v][1], mesh.positions[v][2]});
    };
    each([&](int bone, const gr::Vec3& p) {
        auto& [low, high] = boxes.try_emplace(bone, std::array<gr::Vec3, 2>{p, p}).first->second;
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)}, high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    });
    std::map<int, BoneBall> balls;
    for (const auto& [bone, box] : boxes) balls[bone] = {bone, (box[0] + box[1]) * 0.5f, 0};
    each([&](int bone, const gr::Vec3& p) { BoneBall& b = balls[bone]; b.radius = std::max(b.radius, gr::length(p - b.middle)); });
    std::vector<BoneBall> out;
    for (const auto& [bone, b] : balls) out.push_back(b);
    return out;
}

void LevelRenderer::make_mover_pipelines(int views) {
    auto shader = [&](const unsigned char* code, size_t size, bool vertex, Uint32 buffers) {
        SDL_GPUShader* s = gpu_.create_shader({code, size, "", "", "", ""}, vertex, vertex ? 0 : 1, 1, buffers);
        if (!s) fail("a shader");
        return s;
    };
#define ISO_SHADER(name, buffers) (views > 1 ? shader(shaders::name##_multiview_spv, sizeof shaders::name##_multiview_spv, true, buffers) : shader(shaders::name##_spv, sizeof shaders::name##_spv, true, buffers))
    SDL_GPUShader *const vs[2] = {ISO_SHADER(movers_vert, 0), ISO_SHADER(movers_vert_skinned, 1)}, *const fs = shader(gr::shaders::movers_frag_spv, sizeof gr::shaders::movers_frag_spv, false, 0);
#undef ISO_SHADER
    const SDL_GPUVertexBufferDescription buffers[3] = {{0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}, {1, sizeof(Mover), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}, {2, sizeof(Skin), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0}};
    SDL_GPUVertexAttribute attributes[10] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}};
    for (Uint32 k = 0; k < 6; k++) attributes[1 + k] = {1 + k, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, k * 16};
    attributes[8] = {8, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 4};
    const SDL_GPUVertexAttribute through{9, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, 96};
    for (int skinned = 0; skinned < (skin_ ? 2 : 1); skinned++) {
        attributes[skinned ? 9 : 7] = through;
        if (skinned) attributes[7] = {7, 2, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, 0};
        SDL_GPUColorTargetDescription target{};
        target.format = kMoved;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vs[skinned];
        info.fragment_shader = fs;
        info.vertex_input_state = {buffers, skinned ? 3u : 2u, attributes, skinned ? 10u : 8u};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.enable_depth_clip = true;
        info.depth_stencil_state.enable_depth_test = info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
        info.target_info = {&target, 1, kMovedDepth, true, 0, 0, 0};
#ifdef SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER
        if (views > 1) {
            info.props = SDL_CreateProperties();
            SDL_SetNumberProperty(info.props, SDL_PROP_GPU_GRAPHICSPIPELINE_CREATE_VIEW_COUNT_NUMBER, views);
        }
#endif
        mover_pipelines_[skinned] = SDL_CreateGPUGraphicsPipeline(gpu_.device(), &info);
        if (info.props) SDL_DestroyProperties(info.props);
        if (!mover_pipelines_[skinned]) fail("a pipeline");
    }
    for (SDL_GPUShader* s : {vs[0], vs[1], fs}) SDL_ReleaseGPUShader(gpu_.device(), s);
}

void LevelRenderer::draw_movers(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& now, const Views& last) {
    const int other = now.count > 1 ? 1 : 0;
    const gr::Mat4 matrices[4] = {now.view_proj[0], now.view_proj[other], last.view_proj[0], last.view_proj[other]};
    SDL_PushGPUVertexUniformData(cmd, 0, matrices, sizeof matrices);
    int bound = -1;
    for (size_t i = 0; i < moved_.size(); i++) {
        const Moved& m = moved_[i];
        if (bound != int(m.skinned)) {
            bound = m.skinned;
            SDL_BindGPUGraphicsPipeline(pass, mover_pipelines_[bound]);
            const SDL_GPUBufferBinding vb[3] = {{vertices_, 0}, {movers_, 0}, {skin_, 0}}, ib{indices_, 0};
            SDL_BindGPUVertexBuffers(pass, 0, vb, m.skinned ? 3 : 2);
            if (m.skinned) SDL_BindGPUVertexStorageBuffers(pass, 0, &bones_, 1);
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        }
        const Geometry& g = geometry_[size_t(m.geometry)];
        SDL_DrawGPUIndexedPrimitives(pass, g.index_count, 1, g.first_index, g.vertex, Uint32(i));
    }
}

void LevelRenderer::set_samples(SDL_GPUSampleCount samples) {
    SDL_WaitForGPUIdle(gpu_.device());
    for (auto& form : lean_) for (auto*& p : form) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), p), p = nullptr;
    for (auto*& p : inside_) if (p) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), p), p = nullptr;
    for (auto& form : pipelines_) for (auto& skinned : form) for (auto& kind : skinned) for (auto*& p : kind) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), p), p = nullptr;
    for (auto*& p : particle_pipelines_[0]) if (p) SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), p), p = nullptr;
    SDL_ReleaseGPUGraphicsPipeline(gpu_.device(), hide_pipeline_), hide_pipeline_ = nullptr;
    release_planets(false);
    make_pipelines(made_.color, made_.depth, samples, made_.views, made_.foveated);
}

LevelRenderer::~LevelRenderer() {
    SDL_GPUDevice* d = gpu_.device();
    for (auto& form : lean_) for (auto* p : form) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto* p : inside_) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto& form : pipelines_) for (auto& skinned : form) for (auto& kind : skinned) for (auto* p : kind) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto* p : mover_pipelines_) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    if (hide_pipeline_) SDL_ReleaseGPUGraphicsPipeline(d, hide_pipeline_);
    for (auto& kind : particle_pipelines_) for (auto* p : kind) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto* p : visor_pipelines_) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (auto& kind : mark_pipelines_) for (auto* p : kind) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    for (const Visor& v : visors_) SDL_ReleaseGPUBuffer(d, v.corners), SDL_ReleaseGPUBuffer(d, v.indices);
    if (puff_buffer_) SDL_ReleaseGPUBuffer(d, puff_buffer_);
    if (puff_staging_) SDL_ReleaseGPUTransferBuffer(d, puff_staging_);
    if (watch_staging_) SDL_ReleaseGPUTransferBuffer(d, watch_staging_);
    if (seeds_) SDL_ReleaseGPUBuffer(d, seeds_);
    if (wisps_) SDL_ReleaseGPUTexture(d, wisps_);
    if (label_names_) SDL_ReleaseGPUTexture(d, label_names_);
    if (label_sampler_) SDL_ReleaseGPUSampler(d, label_sampler_);
    release_haze();
    release_planets(true);
    for (auto& skinned : shadow_pipelines_) for (auto& cut : skinned) for (auto* p : cut) if (p) SDL_ReleaseGPUGraphicsPipeline(d, p);
    if (caster_buffer_) SDL_ReleaseGPUBuffer(d, caster_buffer_);
    if (caster_staging_) SDL_ReleaseGPUTransferBuffer(d, caster_staging_);
    if (mover_staging_) SDL_ReleaseGPUTransferBuffer(d, mover_staging_);
    for (auto* b : {vertices_, indices_, instances_, movers_, skin_, bones_, lights_, cells_, lists_, rooms_}) SDL_ReleaseGPUBuffer(d, b);
    SDL_ReleaseGPUTransferBuffer(d, staging_);
    if (bone_staging_) SDL_ReleaseGPUTransferBuffer(d, bone_staging_);
    if (light_staging_) SDL_ReleaseGPUTransferBuffer(d, light_staging_);
    for (auto* t : textures_) SDL_ReleaseGPUTexture(d, t);
    SDL_ReleaseGPUTexture(d, flat_);
    for (auto* t : grades_) SDL_ReleaseGPUTexture(d, t);
}

// The lights of our flares: the great one, that lights the room, and small bright ones about their burning ends. The numbers are the game's, of one of its own.
void LevelRenderer::light_fires() {
    using S = FlareSurfaces;
    if (!(effects.flare & Effects::FlareLight)) return;
    for (const auto& [id, b] : burning_) {
        const auto put = [&, id = id](S::Part part, float along, gr::Vec3 color, float end, float near) {
            if (flare_.of[size_t(part)] < 0 || !(color.x > 1e-4f)) return;
            const float* const r = b.is.rows;
            const bool great = part == S::Great;
            Light l{};
            for (size_t a = 0; a < 3; a++) { for (size_t k = 0; k < 3; k++) l.axis[k][a] = r[a * 4 + k]; l.position[a] = r[a * 4 + 3] + r[a * 4 + 1] * along; }
            l.color = {color.x, color.y, color.z}, l.end = end, l.near = near, l.visibility = 1, l.type = Light::Point, l.radius = l.aspect = l.gloss = 1;
            if (great) l.defocus = 0.36f, l.begin = 1, l.outer = 0.9239f, l.inner = 0.9813f, l.bounce = 4, l.features = Light::Specular | Light::Area;
            else l.defocus = 1, l.begin = 1e-5f, l.outer = 0, l.inner = 0.999f, l.bounce = 0.2f, l.features = Light::Specular | Light::Physical | 0x60;
            lit_.push_back({~(uint64_t(1) << 40 | uint64_t(uint32_t(id)) << 4 | uint64_t(part)), l});
        };
        const float age = b.is.age;
        put(S::Great, 0.1263f, gr::Vec3{1, 0.0273f, 0.003f} * FlareFire::great(age), 4, 0.1f);
        put(S::Bright, 0.1133f, gr::Vec3{100, 47.932f, 23.455f} * (FlareFire::burns(age) ? FlareFire::strength(age) : 0), 0.1f, 0.1f);
        put(S::StrikesBright, 0.1f, gr::Vec3{3, 1.475f, 0.864f} * FlareFire::struck(age), 0.1f, 0.1f);
        put(S::Flash, 0.1f, gr::Vec3{4.6f, 2.26f, 1.33f} * FlareFire::flash(age), 0.3f, 0.13f);
    }
}

void LevelRenderer::prepare(SDL_GPUCommandBuffer* cmd, const Views& views, const Look& look) {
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
    moved_.clear(), moving_balls_.clear();
    const Uint64 began = SDL_GetTicksNS();
    const gr::Vec3 eye = views.count > 1 ? (views.eye[0] + views.eye[1]) * 0.5f : views.eye[0];
    burn();
    if (live_) {
        lit_.clear(), great_ = -1;
        for (const auto& [id, light] : live_lights_) {
            if (own_flares && light.flare) continue;
            lit_.push_back(light);
            if (const auto& p = light.light.position; !dark.empty() && darkened({p[0], p[1], p[2]})) lit_.back().light.visibility = 0;
            if (along.empty()) continue;
            Light& l = lit_.back().light;
            float rows[12];
            for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) rows[a * 4 + k] = k < 3 ? l.axis[k][a] : l.position[a];
            const Move* const with = goes_along(rows);
            if (!with) continue;
            for (size_t a = 0; a < 3; a++) for (size_t k = 0; k < 4; k++) (k < 3 ? l.axis[k][a] : l.position[a]) = rows[a * 4 + k];
            const bool great = l.end > 3; // (of all it has in a hand the one that lights the room)
            if (great && with->held && (with->shows == Move::Begins || (with->shows == Move::All && l.color[0] > 1.5f))) great_ = with->shows, great_at_ = {l.position[0], l.position[1], l.position[2]};
            if (with->shows == Move::Begins) {
                const float by = great ? 1 + 0.12f * float(std::sin(shown_clock() * 23) * std::sin(shown_clock() * 9.1)) : 0;
                l.color[0] = burns_.x * by, l.color[1] = burns_.y * by, l.color[2] = burns_.z * by, l.visibility = 1;
            } else if (with->shows == Move::Goes) { if (l.end > 0.5f) l.visibility = 0; }
            else if (with->held && great && l.color[0] > 1.5f) burns_ = burns_ + (gr::Vec3{l.color[0], l.color[1], l.color[2]} * l.visibility - burns_) * 0.03f;
            if (!(effects.flare & Effects::FlareLight)) l.visibility = 0;
        }
        light_fires();
        if (try_torch && torch_first_ >= 0) { // (else as if held low, to the right)
            Light l = torch_light_;
            const gr::Mat4& m = views.view_proj[0];
            gr::Vec3 rows[3] = {gr::normalize(gr::Vec3{m.at(0, 0), m.at(0, 1), m.at(0, 2)}), gr::normalize(gr::Vec3{m.at(1, 0), m.at(1, 1), m.at(1, 2)}), gr::normalize(gr::Vec3{m.at(3, 0), m.at(3, 1), m.at(3, 2)})};
            gr::Vec3 at = eye + rows[0] * 0.2f - rows[1] * 0.25f;
            if (torch_held.is) at = torch_held.at, std::copy(torch_held.axes, torch_held.axes + 3, rows);
            const float to[3] = {at.x, at.y, at.z};
            for (int k = 0; k < 3; k++) l.position[k] = to[k], l.axis[k][0] = rows[k].x, l.axis[k][1] = rows[k].y, l.axis[k][2] = rows[k].z;
            lit_.push_back({~0ull, l, true});
        }
        for (const Elsewhere& e : elsewhere) if (e.place >= 0 && e.opacity >= 1 && !e.worn) { // what is carried about: its shadow, and the light on it
            const auto was = elsewhere_before_.find(e.place);
            if (was != elsewhere_before_.end() && std::equal(e.rows, e.rows + 12, was->second.begin())) continue;
            const Place& p = places_[size_t(e.place)];
            for (const int k : p.parts) {
                Part part = parts_[size_t(k)];
                if (part.group >= 0 && part.from > 0) continue;
                if (was != elsewhere_before_.end()) std::copy_n(was->second.data(), 12, part.instance.rows), put(part);
                stirred_.push_back({part.center.x, part.center.y, part.center.z, part.radius});
                std::copy_n(e.rows, 12, part.instance.rows), put(part);
                stirred_.push_back({part.center.x, part.center.y, part.center.z, part.radius});
            }
            if (!bounce_ || !p.loose || p.parts.empty()) continue;
            Part first = parts_[size_t(p.parts[0])];
            std::copy_n(e.rows, 12, first.instance.rows), put(first);
            const std::array<float, 4> at = bounce_->follow(uint64_t(e.place) << 1 | 1, first.center, false);
            if (at[2] >= 0) for (const int k : p.parts) if (parts_[size_t(k)].instance.lightmap[0] == 0) parts_[size_t(k)].instance.lightmap = at;
        }
        plan_shadows(eye, planes, views.count);
        light_around(cmd, eye);
        find_strips(now_);
    }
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
    auto* movers = live_ ? static_cast<Mover*>(SDL_MapGPUTransferBuffer(gpu_.device(), mover_staging_, true)) : nullptr;
    std::map<int, BoneBall> figure_balls; // of the figure whose meshes are being gone through, by bone
    auto mover = [&](int geometry, bool skinned, const gr::Vec3& middle = {}, float radius = 0) -> Mover* {
        if (!movers || moved_.size() >= kMostMovers) return nullptr;
        moved_.push_back({geometry, skinned});
        if (skinned) { // (a ball a bone: one about all of a character was all of the view, with her a quarter of it)
            if (const auto of = bone_balls_.find(geometry); of != bone_balls_.end()) for (const BoneBall& b : of->second) {
                const auto [is, first] = figure_balls.try_emplace(b.bone, b);
                if (first) continue;
                BoneBall& o = is->second; // (of all its meshes that this bone moves)
                const gr::Vec3 way = b.middle - o.middle;
                const float apart = gr::length(way);
                if (apart + b.radius <= o.radius) continue;
                if (apart + o.radius <= b.radius) { o = b; continue; }
                const float all = (apart + o.radius + b.radius) / 2;
                o.middle = o.middle + way * ((all - o.radius) / apart), o.radius = all;
            }
            return &movers[moved_.size() - 1];
        }
        if (moving_balls_.empty() || moving_balls_.back().radius != radius || gr::length(moving_balls_.back().middle - middle) > 0) moving_balls_.push_back({middle, radius});
        return &movers[moved_.size() - 1];
    };
    for (const int k : taken_) places_[size_t(k)].taken = false;
    taken_.clear();
    for (const Elsewhere& e : elsewhere) if (e.place >= 0) places_[size_t(e.place)].taken = true, taken_.push_back(e.place);
    // The screens of terminals: the antialiasing keeps little of what was on them, and nothing while the film changes (temporal.frag).
    std::map<int, float> fresh;
    if (movers) for (const Screen& s : screens_) if (screen_shown(s) && gr::length(screen_at(s) - eye) < 8) {
        const auto film = films_.find(screen_film(s));
        if (film != films_.end()) fresh[s.part] = SDL_GetTicksNS() - film->second.changed < 120'000'000 ? 1.0f : 0.3f;
    }
    // What glows by our doing, as it grows brighter or darker: smoothed as if it stood still it lagged behind, and a finger that left a button left its own shape there, in the brightness of now.
    std::map<int, float> glows;
    if (movers) {
        for (const Button& b : buttons_) if (b.glow > 0) glows[b.place] = b.glow;
        if (keypad_calls >= 0 && keypad_glow > 0) glows[parts_[size_t(keypads_[size_t(keypad_calls)].part)].place] = keypad_glow;
        for (const auto& [place, much] : lamps) glows[place] = 1 + much; // (0: it is held dark)
        const auto differs = [&](int place, float much) { if (const auto was = glowed_.find(place); was == glowed_.end() ? much > 0 : was->second != much) for (const int k : places_[size_t(place)].parts) fresh.try_emplace(k, kGlowing); };
        for (const auto& [place, much] : glows) differs(place, much);
        for (const auto& [place, much] : glowed_) if (!glows.contains(place)) differs(place, 0);
        glowed_ = std::move(glows);
    }
    // And what glows as something to use, by the game's word (orange) or as a thing for a hand: all of a color as bright.
    const bool orange = movers && look.glow != glow_before_, flares_up = std::abs(look.glow - glow_before_) > 0.01f; // (as it comes or goes, and not only beats)
    glow_before_ = look.glow;
    std::map<int, float> shone;
    auto by_strips = [&](const Part& p) {
        for (const auto& s : strips_) if (const gr::Vec3 d = p.center - gr::Vec3{s[0], s[1], s[2]}; gr::dot(d, d) < (s[3] + p.radius) * (s[3] + p.radius)) return true;
        return false;
    };
    Uint32 at = 0;
    // Its instance written, and how it moved, when it is in view.
    auto put_out = [&](size_t i, bool blended, float& nearest) {
        const Part& p = parts_[i];
        if ((live_ && !places_[size_t(p.place)].shown) || places_[size_t(p.place)].taken) return false;
        if (p.under && (!effects.housings || !(p.under & 0xFFFFFF) || std::max({p.instance.vertex_scale[0], p.instance.vertex_scale[1], p.instance.vertex_scale[2]}) < 0.01f)) return false;
        if (p.cell >= 0 && !cell_seen_[size_t(p.cell)]) return false;
        if (p.group >= 0 && (away_[size_t(p.group)] < p.from || away_[size_t(p.group)] >= p.to)) return false;
        const float away = gr::length(p.center - views.eye[0]) - p.radius;
        if (p.radius < culling.smallest * away) return false;
        if (!in_view(p.center, p.half, p.radius)) return false;
        out[at] = p.instance;
        if (!effects.probes && out[at].lightmap[0] == 0) out[at].lightmap[2] = -1;
        at++;
        for (const auto& [place, much] : lamps) if (place == p.place) {
            Emits e = places_[size_t(place)].emits;
            e.flags = much > 0 ? e.flags & ~Uint32(Emits::Off) : e.flags | Emits::Off, e.strength = std::max(e.strength, 1.0f) * much;
            out[at - 1].emits = packed(e);
        }
        if (keypad_calls >= 0 && keypad_glow > 0 && keypads_[size_t(keypad_calls)].part == int(i)) { // (its numbers alone are bright in its picture)
            Emits e = places_[size_t(p.place)].emits;
            for (const int k : {0, 2}) e.tint[size_t(k)] *= 1 - 0.93f * keypad_glow;
            e.strength *= 1 + 5 * keypad_glow, e.flags |= Emits::Known;
            out[at - 1].emits = packed(e);
        }
        if (live_ && places_[size_t(p.place)].lit) out[at - 1].room = room_of(p.instance.room) + kGlows;
        if (p.button >= 0) {
            const Button& b = buttons_[size_t(p.button)];
            Instance& to = out[at - 1];
            to.rows[3] -= b.out.x * b.in, to.rows[7] -= b.out.y * b.in, to.rows[11] -= b.out.z * b.in;
            if (b.glow > 0) to.room = room_of(p.instance.room) + 3 * kGlows;
        }
        if (!rows_before_.empty())
            if (const auto was = rows_before_.find(int(i)); was != rows_before_.end())
                if (Mover* m = mover(p.geometry, false, p.center, p.radius)) std::copy_n(p.instance.rows, 12, m->now), std::copy_n(was->second.data(), 12, m->was), m->through = blended;
        if (!fresh.empty()) if (const auto is = fresh.find(int(i)); is != fresh.end())
            if (Mover* m = mover(p.geometry, false, p.center, p.radius)) std::copy_n(p.instance.rows, 12, m->now), std::copy_n(p.instance.rows, 12, m->was), m->through = -is->second;
        if (orange && !blended && away < 6 && out[at - 1].room - room_of(out[at - 1].room) == kGlows && !rows_before_.contains(int(i)) && !fresh.contains(int(i)))
            if (Mover* m = mover(p.geometry, false, p.center, p.radius)) std::copy_n(p.instance.rows, 12, m->now), std::copy_n(p.instance.rows, 12, m->was), m->through = flares_up ? 4.0f : -kGlowing;
        nearest = std::min(nearest, away);
        return true;
    };
    for (const Batch& b : batches_) {
        const Uint32 first = at;
        const bool blended = surfaces_[size_t(b.surface)].kind == Blended;
        float nearest = 1e9f;
        bool strips = false;
        for (size_t i = b.first; i < b.first + b.count; i++) {
            // What is seen through is drawn one by one, so that its order never hangs on what else is in view.
            if (parts_[i].other >= 0 || !put_out(i, blended, nearest)) continue;
            if (!blended) strips = strips || by_strips(parts_[i]);
            else drawn_.push_back({b.geometry, b.surface, at - 1, 1, gr::length(parts_[i].center - eye)});
        }
        if (at > first && !blended) drawn_.push_back({b.geometry, b.surface, first, at - first, nearest, false, strips});
    }
    for (const int i : others_) {
        const Part& p = parts_[size_t(i)];
        const bool blended = surfaces_[size_t(p.other)].kind == Blended;
        float nearest = 1e9f;
        if (put_out(size_t(i), blended, nearest)) drawn_.push_back({p.geometry, p.other, at - 1, 1, blended ? gr::length(p.center - eye) : nearest, false, by_strips(p)});
    }
    std::map<int, std::array<float, 12>> went;
    for (const Elsewhere& e : elsewhere) if (e.place >= 0 && e.opacity > 0) {
        const auto was = elsewhere_before_.find(e.place);
        std::copy_n(e.rows, 12, went[e.place].begin());
        // How brightly it glows (level.frag), and whether that is another than in the last frame. Lying there as it beats, it is as a button; as it moves, or is taken or let go, nothing of the old light is to go along with it.
        const float glows = e.cued ? look.cue : e.glows ? (e.keeps ? std::max(look.glow, look.calls) : look.glow) : e.calls ? look.calls : e.tells ? look.calls * 0.16f : 0;
        shone[e.place] = glows;
        const auto lit = shone_.find(e.place);
        const float relit = lit == shone_.end() ? 0 : std::abs(glows - lit->second);
        for (const int k : places_[size_t(e.place)].parts) {
            Part p = parts_[size_t(k)];
            if (p.group >= 0 && p.from > 0) continue; // (its nearest shape)
            std::copy_n(e.rows, 12, p.instance.rows);
            p.instance.room = room_of(p.instance.room) + (e.cued ? 4 * kGlows : e.glows ? (e.keeps ? 5 : 2) * kGlows : e.calls ? 6 * kGlows : e.tells ? 7 * kGlows : 0);
            put(p);
            if (!in_view(p.center, p.half, p.radius)) continue;
            int as = p.other >= 0 ? p.other : batch_surface_[size_t(k)];
            if (e.opacity < 1 && surfaces_[size_t(as)].kind != Blended) {
                const auto [clear, fresh] = clear_of_.try_emplace(as, int(surfaces_.size()));
                if (fresh) {
                    Surface s = surfaces_[size_t(as)];
                    s.kind = Blended, s.flags[0] |= IsBlended;
                    surfaces_.push_back(s);
                }
                as = clear->second;
            }
            const bool blended = surfaces_[size_t(as)].kind == Blended;
            p.instance.diffuse_scale[3] *= e.opacity;
            out[at] = p.instance;
            if (!effects.probes && out[at].lightmap[0] == 0) out[at].lightmap[2] = -1;
            const bool moves = was != elsewhere_before_.end() && was->second != went[e.place];
            if (was != elsewhere_before_.end() && !moves && !blended && relit > 0 && relit < 0.02f && gr::length(p.center - eye) < 6) {
                if (Mover* m = mover(p.geometry, false, p.center, p.radius)) std::copy_n(e.rows, 12, m->now), std::copy_n(e.rows, 12, m->was), m->through = -kGlowing;
            } else if (was != elsewhere_before_.end() && (blended || moves || relit > 0)) // (what is seen through, standing still too: as the head turns, the frame has only the depth of what is behind it)
                if (Mover* m = mover(p.geometry, false, p.center, p.radius)) std::copy_n(e.rows, 12, m->now), std::copy_n(was->second.data(), 12, m->was), m->through = float(blended) + (relit > 0 ? 4.0f : 0.0f);
            drawn_.push_back({p.geometry, as, at++, 1, gr::length(p.center - eye), false, by_strips(p), e.worn && effects.helmet && suit_helmets_.contains(e.place)});
        }
    }
    elsewhere_before_ = std::move(went), shone_ = std::move(shone);
    const Uint32 figures_from = at;
    beat_watch();
    // Her hands: the bones for them after the game's own. Of the two sets the game has of them, the one it would show.
    posed_.resize(game_bones_);
    const Uint32 hand_bones = Uint32(game_bones_ / 12);
    const bool holds = own_hands && !scene_hands && rig_.ready() && (hands[0].is || hands[1].is) && hand_bones + HandRig::kBones <= kMostBones;
    if (holds) posed_.resize(game_bones_ + HandRig::kBones * 12), rig_.pose(hands, posed_.data() + game_bones_);
    ghost_shapes_.clear(), ghost_bones_ = 0;
    if (holds && ghosts.any() && hand_bones + 2 * HandRig::kBones <= kMostBones) {
        ghost_bones_ = hand_bones + HandRig::kBones, posed_.resize(posed_.size() + HandRig::kBones * 12);
        HandPose as[2] = {ghosts.hands[0], ghosts.hands[1]};
        for (int h = 0; h < 2; h++) as[h].is = ghosts.much[h] > 0;
        rig_.pose(as, posed_.data() + size_t(ghost_bones_) * 12);
    }
    std::vector<uint64_t> hand_parts;
    for (const auto& [id, f] : figures_) if (f.own && f.hands && !(f.object.hidden & ~LIVE_OWN)) hand_parts.push_back(id);
    if (!hand_parts.empty()) hand_parts_ = hand_parts;
    std::unordered_map<uint64_t, Uint32> poses;
    for (const auto& [id, f] : figures_) {
        const LiveObject& o = f.object;
        const bool hand = own_hands && !scene_hands && f.own && f.hands;
        if (hand ? !holds || o.bones != HandRig::kBones || std::find(hand_parts_.begin(), hand_parts_.end(), id) == hand_parts_.end()
                 : (o.hidden & ~LIVE_OWN) || (f.own && !own_body && !scene_body) || !o.bones || size_t(o.pose + o.bones) * 12 > game_bones_) continue;
        const Uint32 first_bone = hand ? hand_bones : o.pose;
        const gr::Vec3 center = hand ? hands[hands[0].is ? 0 : 1].at : gr::Vec3{o.rows[3], o.rows[7], o.rows[11]};
        const float distance = gr::length(center - eye);
        const float away = culling.lods ? distance * culling.lod_scale : 0;
        const auto before = pose_before_.find(id);
        const float* const pose = posed_.data() + size_t(first_bone) * 12;
        const float* const then = before != pose_before_.end() && size_t(before->second + o.bones) * 12 <= posed_before_.size() ? posed_before_.data() + size_t(before->second) * 12 : nullptr;
        const bool moves = then && std::memcmp(pose, then, size_t(o.bones) * 48) != 0 && std::hypot(pose[3] - then[3], pose[7] - then[7], pose[11] - then[11]) < 1; // (else put elsewhere)
        poses.emplace(id, first_bone);
        // (All of her by what is about her eyes, as the game has it.)
        const std::array<float, 4> around = bounce_ && effects.probes ? bounce_->follow(id << 1, f.own ? eye : gr::Vec3{center.x, center.y + 1, center.z}, true) : std::array<float, 4>{0, 0, -1, -1};
        for (const FigurePart& p : f.parts) {
            if (away < p.from || away >= p.to || at - figures_from >= kMostFigureParts || p.reach < culling.smallest * (distance - p.reach)) continue;
            const gr::Vec3 half[3] = {{p.reach, 0, 0}, {0, p.reach, 0}, {0, 0, p.reach}};
            if (!hand && !in_view(center, half, p.reach)) continue;
            Instance& i = out[at];
            std::memset(i.rows, 0, sizeof i.rows);
            i.rows[0] = float(first_bone);
            i.room = -1;
            i.lightmap = around;
            set_constants(i, o.constants);
            const int surface = figure_surfaces_[size_t(p.renderable)];
            if (effects.watch && watch_surfaces_.contains(surface)) {
                Emits e;
                e.tint = WatchFace::light(health), e.strength = WatchFace::strength(look_.exposure), e.flags = Emits::Known | Emits::Absolute;
                i.emits = packed(e);
            }
            const auto cut = hand ? cut_of_.find(p.geometry) : cut_of_.end();
            const int geometry = cut == cut_of_.end() ? p.geometry : cut->second[0];
            if (cut != cut_of_.end()) drawn_.push_back({cut->second[1], black_, at, 1, distance, true});
            if (hand && ghost_bones_ && surfaces_[size_t(surface)].kind != Blended) ghost_shapes_.push_back(geometry);
            drawn_.push_back({geometry, surface, at++, 1, distance, true});
            const Mover went{{float(first_bone)}, {float(kMostBones + (then ? before->second : 0))}, surfaces_[size_t(surface)].kind == Blended ? 1.0f : 0.0f};
            if (watch_new_ > 0 && watch_surfaces_.contains(surface)) {
                // (Of the heart alone: as new it is drawn without what smooths its edges, and all of the dial would twitch.)
                const auto heart = watch_hearts_.find(geometry);
                const bool whole = watch_whole_ || heart == watch_hearts_.end();
                if (Mover* m = mover(whole ? geometry : heart->second, true)) *m = went, m->through = -watch_new_, m->was[0] = moves ? went.was[0] : went.now[0];
                if (!whole && moves) if (Mover* m = mover(geometry, true)) *m = went;
            } else if (moves)
                for (const int g : {geometry, cut == cut_of_.end() ? -1 : cut->second[1]}) // (the hollow of her wrist goes along)
                    if (Mover* m = g < 0 ? nullptr : mover(g, true)) *m = went;
        }
        for (const auto& [bone, b] : figure_balls) {
            if ((size_t(first_bone) + size_t(bone) + 1) * 12 > posed_.size()) continue;
            const float* const r = pose + size_t(bone) * 12;
            float most = 0; // how much it is stretched
            for (int k = 0; k < 3; k++) most = std::max(most, r[k] * r[k] + r[4 + k] * r[4 + k] + r[8 + k] * r[8 + k]);
            const auto row = [&](int k) { return r[k * 4] * b.middle.x + r[k * 4 + 1] * b.middle.y + r[k * 4 + 2] * b.middle.z + r[k * 4 + 3]; };
            if (most > 0) moving_balls_.push_back({{row(0), row(1), row(2)}, b.radius * std::sqrt(most)});
        }
        figure_balls.clear();
    }
    SDL_UnmapGPUTransferBuffer(gpu_.device(), staging_);
    if (movers) SDL_UnmapGPUTransferBuffer(gpu_.device(), mover_staging_);
    rows_before_.clear();
    pose_before_ = std::move(poses);
    cull_ms_ = double(SDL_GetTicksNS() - began) / 1e6;
    // Solid ones first, the nearest first; blended ones last, the farthest first.
    std::stable_sort(drawn_.begin(), drawn_.end(), [&](const Drawn& a, const Drawn& b) {
        const Kind ka = surfaces_[size_t(a.surface)].kind, kb = surfaces_[size_t(b.surface)].kind;
        return ka != kb ? ka < kb : ka == Blended ? a.nearest > b.nearest : a.nearest < b.nearest;
    });
    gather_casters();
    draw_watch(cmd);
    const bool bent = at > figures_from || std::any_of(casts_.begin(), casts_.end(), [](const Cast& c) { return c.skinned; });
    const size_t old_bones = std::any_of(moved_.begin(), moved_.end(), [](const Moved& m) { return m.skinned; }) ? posed_before_.size() * 4 : 0;
    if (bent) {
        auto* const to = static_cast<Uint8*>( SDL_MapGPUTransferBuffer(gpu_.device(), bone_staging_, true));
        if (!to) return;
        std::memcpy(to, posed_.data(), posed_.size() * 4);
        if (old_bones) std::memcpy(to + kMostBones * 48, posed_before_.data(), old_bones);
        SDL_UnmapGPUTransferBuffer(gpu_.device(), bone_staging_);
    }
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    if (bent) {
        const SDL_GPUTransferBufferLocation from{bone_staging_, 0};
        const SDL_GPUBufferRegion to{bones_, 0, Uint32(posed_.size() * 4)};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
        const SDL_GPUTransferBufferLocation old{bone_staging_, kMostBones * 48};
        const SDL_GPUBufferRegion old_to{bones_, kMostBones * 48, Uint32(old_bones)};
        if (old_bones) SDL_UploadToGPUBuffer(copy, &old, &old_to, false);
    }
    if (!moved_.empty()) {
        const SDL_GPUTransferBufferLocation old{mover_staging_, 0};
        const SDL_GPUBufferRegion old_to{movers_, 0, Uint32(moved_.size() * sizeof(Mover))};
        SDL_UploadToGPUBuffer(copy, &old, &old_to, true);
    }
    posed_before_ = posed_;
    const SDL_GPUTransferBufferLocation from{staging_, 0};
    const SDL_GPUBufferRegion to{instances_, 0, Uint32(at * sizeof(Instance))};
    if (at) SDL_UploadToGPUBuffer(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    gather_particles(cmd, views);
    gather_visors();
    gather_haze(views, in_view);
    draw_shadows(cmd);
    if (bounce_ && bounce_parts > 0) {
        bounce_->glow(cmd, [&](int place) { // (what a script tints, hides or gives another surface)
            const Place& p = places_[size_t(place)];
            if (p.shown) for (const int k : p.parts) {
                const Part& part = parts_[size_t(k)];
                if (surfaces_[size_t(part.other >= 0 ? part.other : batch_surface_[size_t(k)])].flags[0] & Emissive) return p.emits;
            }
            return Emits{};
        });
        bounce_->forget();
        bounce_->update(cmd, {lights_, cells_, lists_, grid_, grid_size_}, bounce_parts);
    }
}

DrawStats LevelRenderer::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Views& views, const Look& look) {
    DrawStats stats;
    stats.cull_ms = cull_ms_;
    look_ = look;
    if (drawn_.empty() && planets_.empty()) return stats;
    if (hidden.how[0] > 0) {
        SDL_BindGPUGraphicsPipeline(pass, hide_pipeline_);
        SDL_PushGPUVertexUniformData(cmd, 0, &hidden, sizeof hidden);
        SDL_DrawGPUPrimitives(pass, Lenses::kOutside, 1, Lenses::kInside, 0);
    }
    struct { float eye[2][4]; float grid[4]; Sint32 size[4]; float look[4], round[4], button[4], cue[4], window[3][4]; } frame{};
    for (int v = 0; v < 2; v++) { const gr::Vec3 e = views.eye[v < views.count ? v : 0]; frame.eye[v][0] = e.x; frame.eye[v][1] = e.y; frame.eye[v][2] = e.z; }
    frame.eye[0][3] = look.bias; frame.eye[1][3] = look.depth_in_alpha;
    std::copy_n(grid_, 4, frame.grid);
    std::copy_n(grid_size_, 4, frame.size);
    frame.size[3] = int(look.reflections);
    frame.look[0] = look.exposure; frame.look[1] = look.ambient; frame.look[2] = look.srgb_target; frame.look[3] = look.albedo;
    frame.round[0] = bounce_ ? look.bounce * BounceLight::kOnSurfaces : 0; frame.round[1] = look.bounce_ambient; frame.round[2] = shadows.filter ? 1.0f : 0.0f; frame.round[3] = look.glow;
    for (const Button& b : buttons_) frame.button[0] = std::max(frame.button[0], b.glow);
    std::copy_n(cue_at, 4, frame.cue), frame.button[1] = look.cue, frame.button[2] = look.calls;
    for (const Elsewhere& e : elsewhere) if (e.worn && suit_helmets_.contains(e.place)) { // (level.frag, let_in; its pieces are all made in one place, so any one's will do)
        // What the opening lets through is much as if it were flat, an ellipse that leans: found from rays through the helmet itself, on 5500 of which it is right for all but a quarter of the light.
        constexpr float kHeight = 0.251f, kAhead = -0.136f, kLeans = -0.176f, kWide = 0.128f, kHigh = 0.114f;
        const float own[3][4] = {{1 / kWide, 0, 0, 0}, {0, 1 / kHigh, 0, -kHeight / kHigh}, {0, -kLeans, 1, kLeans * kHeight - kAhead}};
        for (int a = 0; a < 3; a++) {
            frame.window[a][3] = own[a][3];
            for (int k = 0; k < 3; k++) {
                for (int c = 0; c < 3; c++) frame.window[a][k] += own[a][c] * e.rows[k * 4 + c];
                frame.window[a][3] -= frame.window[a][k] * e.rows[k * 4 + 3];
            }
        }
        break;
    }
    const gr::Mat4 matrices[2] = {views.view_proj[0], views.view_proj[views.count > 1 ? 1 : 0]};
    SDL_PushGPUVertexUniformData(cmd, 0, matrices, sizeof matrices);
    SDL_PushGPUFragmentUniformData(cmd, 0, &frame, sizeof frame);
    int bound = -1, surface = -1;
    bool outside = false;
    for (const Drawn& d : drawn_) {
        const Surface& s = surfaces_[size_t(d.surface)];
        if (s.kind == Blended && !std::exchange(outside, true) && draw_planets(cmd, pass, look, stats)) bound = surface = -1;
        if (s.face_shade && !effects.face_shade) continue;
        const int front = culling.faces && !s.two_sided;
        const int whole = (s.flags[0] & (Glass | Eye | Adds)) != 0, inside = d.inside && !whole && !d.skinned && s.kind == Solid && inside_[front] && !(s.flags[0] & ~kInsideMay), form = d.skinned || whole || inside ? -1 : form_of(s, d.strips), wanted = inside ? 90 + front : form >= 0 ? 100 + form * 2 + front : ((whole * 2 + d.skinned) * Kinds + s.kind) * 2 + front;
        if (wanted != bound) {
            bound = wanted;
            stats.changes++;
            SDL_BindGPUGraphicsPipeline(pass, inside ? inside_[front] : form >= 0 ? lean_[form][front] : pipelines_[whole][d.skinned][s.kind][front]);
            const SDL_GPUBufferBinding vb[3] = {{vertices_, 0}, {instances_, 0}, {skin_, 0}}, ib{indices_, 0};
            SDL_BindGPUVertexBuffers(pass, 0, vb, d.skinned ? 3 : 2);
            if (d.skinned) SDL_BindGPUVertexStorageBuffers(pass, 0, &bones_, 1);
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_GPUBuffer* const storage[4] = {lights_, cells_, lists_, rooms_};
            SDL_BindGPUFragmentStorageBuffers(pass, 0, storage, 4);
            const SDL_GPUTextureSamplerBinding all[7] = {{gobos_, gpu_.sampler(false, false)}, {cubes_, gpu_.sampler(true, true)},
                                                         {bounce_ ? bounce_->light() : gpu_.white_texture(), gpu_.sampler(true, true, true)}, {bounce_ ? bounce_->way() : flat_, gpu_.sampler(true, true, true)},
                                                         {maps_->lamps(), maps_->sampler()}, {maps_->torch(), maps_->sampler()}, grade()};
            SDL_BindGPUFragmentSamplers(pass, 6, all, 7);
        }
        if (d.surface != surface) {
            surface = d.surface;
            SDL_GPUTextureSamplerBinding t[6];
            for (int k = 0; k < 6; k++) t[k] = {s.textures[k], gpu_.sampler(false, false)};
            const bool plain = s.clothes && !effects.clothes;
            if (plain && s.flags[0] & Worn) t[2].texture = gpu_.white_texture(); // (t_specular: their wear is in its place)
            SDL_BindGPUFragmentSamplers(pass, 0, t, 6);
            if (plain) {
                Surface less = s;
                less.flags[0] &= ~Uint32(Dirt | Noise | ShadeMap | Worn | Fuzz | Domed);
                SDL_PushGPUFragmentUniformData(cmd, 1, less.tint, offsetof(Surface, textures));
            } else SDL_PushGPUFragmentUniformData(cmd, 1, s.tint, offsetof(Surface, textures));
        }
        const Geometry& g = geometry_[size_t(d.geometry)];
        SDL_DrawGPUIndexedPrimitives(pass, g.index_count, d.count, g.first_index, g.vertex, d.first);
        stats.batches++;
        stats.instances += d.count;
        stats.triangles += size_t(g.index_count) / 3 * d.count;
        stats.lean += form >= 0;
    }
    if (!outside) draw_planets(cmd, pass, look, stats);
    if (!look.depth_in_alpha && !look.albedo && !shown_particles_.empty()) draw_particles(cmd, pass, views, 0, &stats); // (else: draw_over)
    return stats;
}

} // namespace iso
