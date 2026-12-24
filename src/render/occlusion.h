#pragma once

// What a level's walls hide: its occluder triangles drawn into a small depth picture on the CPU, one a view, and boxes
// tested against it. docs/RENDERER.md, Culling.

#include "render/math3d.h"

#include <array>
#include <vector>

namespace iso {

using Triangle = std::array<float, 9>; // three corners in the world

// The occluders, with a box around every few: the file keeps neighbours together.
class Occluders {
public:
    Occluders() = default;
    explicit Occluders(std::vector<Triangle> triangles);
    bool empty() const { return triangles_.empty(); }
    size_t size() const { return triangles_.size(); }

private:
    friend class OcclusionView;
    static constexpr size_t kRun = 16;
    struct Box { gt3r::render::Vec3 middle, half; };
    std::vector<Triangle> triangles_;
    std::vector<Box> boxes_;
};

class OcclusionView {
public:
    static constexpr int kSize = 256, kBlock = 8, kBlocks = kSize / kBlock;
    void draw(const Occluders& occluders, const gt3r::render::Mat4& view_proj);
    // A box given by its middle and its three half edges, in the world. True: the walls hide all of it.
    bool hides(const gt3r::render::Vec3& middle, const gt3r::render::Vec3 (&half)[3]) const;

private:
    struct Point { float x, y, w; };
    void triangle(Point a, Point b, Point c);
    gt3r::render::Mat4 matrix_;
    // 1 / distance along the view: 0 where nothing is. A block's: its farthest.
    std::array<float, size_t(kSize) * kSize> depth_{};
    std::array<float, size_t(kBlocks) * kBlocks> blocks_{};
};

} // namespace iso
