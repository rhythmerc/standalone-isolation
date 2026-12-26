#pragma once

// A level's lights: the placements drawn with the deferred lights' shader family. Layout facts from CathodeLib (MIT).

#include "formats/materials.h"

namespace iso {

struct Light {
    enum Type : uint8_t { Ambient, Strip, Point, Spot, Directional };
    enum Feature : uint16_t { SoftDiffuse = 1, Specular = 2, Shadow = 4, Gobo = 8, DiffuseBias = 128, Area = 256, Square = 512, Physical = 2048, GoboFlip = 32768 };
    std::array<float, 3> position, axis[3]; // the placement's rows
    std::array<float, 3> color;
    float defocus, begin, end, near, softness, bias, outer, inner, radius, gloss; // (outer: half a strip's length; outer and inner: a spot's half angles' cosines)
    float aspect; // a square spot's: how many times as wide as high
    TextureRef gobo{-1, 0}; // the picture in a spot's beam (Gobo)
    float visibility;
    float bounce; // how much of it goes round (formats/bounce.h): 0 to 4
    uint8_t type;
    uint16_t features;
};

// From a placement's transform and constants, as the level file has them; its gobo is the first picture of its material.
Light make_light(const std::array<float, 16>& transform, const uint8_t* constants, const Material* material = nullptr);
std::vector<Light> level_lights(const Level& level, const Materials& materials);

} // namespace iso
