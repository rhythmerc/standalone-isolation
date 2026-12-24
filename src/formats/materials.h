#pragma once

// A level's textures, materials and what their shaders ask for: docs/formats/materials.md. Layout facts from CathodeLib (MIT).

#include "formats/level.h"

namespace iso {

enum class TextureFormat : int32_t {
    Rgba32F, Rgba16, Bgra8, Bgrx8, A8, L8, Bc1, Bc2, Bc5, Bc3, Bgra4, Ctx1, Bc6h, Bc7, R16F, Auto
};

struct Image { // one picture's place in its pak: all its mips, the largest first
    uint16_t width = 0, height = 0, depth = 0, mips = 0;
    uint64_t offset = 0, length = 0;
};

struct Texture {
    std::string name;
    TextureFormat format;
    uint32_t state; // 1 sRGB, 2 cube, 16 volume
    Image small, large; // always loaded; streamed in
    const Image& best() const { return large.length ? large : small; }
};

struct TexturePack {
    std::filesystem::path pak;
    std::vector<Texture> textures;
};

struct Shader {
    int family;
    uint64_t features;
    std::vector<uint8_t> samplers, vertex, pixel; // by slot and by parameter: where the material has it, 255 nowhere
};
struct TextureRef { int16_t index, source; }; // source: 0 the level's, 2 the global pack's

struct Material {
    std::string name;
    std::vector<TextureRef> textures;
    int shader;
    std::vector<float> vertex, pixel; // the shaders' constants
    std::array<uint32_t, 3> at{};     // where the first three kinds begin in level_models.cst: with the shader, all but a name of its own
};

struct Materials {
    std::vector<Shader> shaders;
    std::vector<Material> materials;
    // The texture in a sampler slot (1: diffuse, in every family that has one), or null.
    const TextureRef* texture(size_t material, size_t slot) const;
    // A pixel shader parameter's first number, `count` of them there, or null.
    const float* parameter(size_t material, size_t index, size_t count) const;
    // A vertex shader parameter's first number, `count` of them there, or null.
    const float* vertex_parameter(size_t material, size_t index, size_t count) const;
};

TexturePack load_textures(const std::filesystem::path& headers, const std::filesystem::path& pak);
Materials load_materials(const std::filesystem::path& level_folder);
size_t image_bytes(const Texture& texture, const Image& image); // what its size, mips and format come to; 0: unknown
struct Pixels { uint32_t width = 0, height = 0; std::vector<uint8_t> rgba; };
Pixels decode_top(const TexturePack& pack, const Texture& texture); // empty: a format not read yet

} // namespace iso
