#pragma once

// A level of the player's install, read for drawing: docs/formats/level.md. Layout facts from CathodeLib (MIT).

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace iso {

using Bytes = std::vector<uint8_t>;

struct Attribute { uint32_t stream, type, usage, index; };
using VertexFormat = std::vector<Attribute>;

struct Submesh {
    std::string model, name;
    float min[3], max[3], lod_min, lod_max;
    int next_model, next_lod, material; // the next submesh of its LOD, the first of the next LOD (-1: none)
    uint32_t flags;
    uint16_t format, scale, vertices, indices;
    std::vector<uint8_t> bones; // a skinned one's: a vertex's bone n is the skeleton's bones[n]
    Bytes data; // empty: not in this level's pak
};

struct Mesh {
    std::vector<std::array<float, 3>> positions, normals, tangents;
    std::vector<float> sides; // the bitangent is cross(tangent, normal) times this
    std::vector<std::array<float, 4>> colors;
    std::vector<std::array<float, 2>> uvs, lightmap; // the second: formats/bounce.h
    std::vector<std::array<uint8_t, 4>> bones, weights; // a skinned one's: the skeleton's bones, weights that add up to 255
    std::vector<uint16_t> indices;
};

struct Renderable { int model_source, model, material_source, material, lod_first; uint8_t lod_count; };
// How a placement's parts that glow do so, in place of what their materials say (docs/formats/level.md).
struct Emits {
    enum Flag : uint32_t { Recolored = 1, Absolute = 2, Off = 4, Known = 8 }; // the picture gives brightness alone; the strength is not times the material's; it is known
    std::array<float, 3> tint{1, 1, 1}; // linear
    float strength = 1, bounce = 0;     // to the eye; to the light that goes round
    uint32_t flags = 0;
};
static_assert(sizeof(Emits) == 24);

struct Placement {
    std::array<float, 16> transform;
    std::array<uint8_t, 180> constants; // by what it draws: a light's (formats/lights.h), a surface's tints
    int first, count;
    uint32_t number; // its own, by which other files name it
    uint32_t cull;
    Emits emits;
};

struct Level {
    std::vector<VertexFormat> formats;
    std::vector<Submesh> submeshes;
    std::vector<Renderable> renderables;
    std::vector<Placement> placements;
};

Bytes read_file(const std::filesystem::path& path);
Level load_level(const std::filesystem::path& folder);
// The level's occluders (world/occluder_triangle_bvh.bin): triangles in the world, three corners each.
std::vector<std::array<float, 9>> load_occluders(const std::filesystem::path& folder);
// Places a person can be, from the navigation mesh (world/state_0/nav_mesh): each polygon's middle, and the eyes'
// height there (standing, crouched, crawling). Not the creature's own ways.
struct Spot { std::array<float, 3> floor; float eyes; };
std::vector<Spot> load_spots(const std::filesystem::path& folder);
Mesh decode(const Submesh& submesh, const VertexFormat& format);

} // namespace iso
