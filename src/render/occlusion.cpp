#include "render/occlusion.h"

#include <algorithm>
#include <cmath>

namespace iso {
namespace gr = gt3r::render;
namespace {
constexpr float kNear = 0.05f;
}

Occluders::Occluders(std::vector<Triangle> triangles) : triangles_(std::move(triangles)) {
    for (size_t i = 0; i < triangles_.size(); i += kRun) {
        float low[3] = {1e9f, 1e9f, 1e9f}, high[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t k = i; k < std::min(i + kRun, triangles_.size()); k++)
            for (size_t c = 0; c < 9; c++) low[c % 3] = std::min(low[c % 3], triangles_[k][c]), high[c % 3] = std::max(high[c % 3], triangles_[k][c]);
        const gr::Vec3 a{low[0], low[1], low[2]}, b{high[0], high[1], high[2]};
        boxes_.push_back({(a + b) * 0.5f, (b - a) * 0.5f});
    }
}

void OcclusionView::draw(const Occluders& occluders, const gr::Mat4& m) {
    matrix_ = m;
    depth_.fill(0);
    // The planes at the sides and the eye: a run of occluders all outside one is left out.
    float planes[5][4];
    for (int c = 0; c < 4; c++) {
        for (int side = 0; side < 4; side++) planes[side][c] = m.at(3, c) + (side & 1 ? -1.0f : 1.0f) * m.at(side / 2, c);
        planes[4][c] = m.at(3, c);
    }
    for (size_t i = 0; i < occluders.triangles_.size(); i++) {
        if (i % Occluders::kRun == 0) {
            const Occluders::Box& b = occluders.boxes_[i / Occluders::kRun];
            bool out = false;
            for (const auto& p : planes)
                out |= p[0] * b.middle.x + p[1] * b.middle.y + p[2] * b.middle.z + p[3] + std::abs(p[0]) * b.half.x + std::abs(p[1]) * b.half.y + std::abs(p[2]) * b.half.z < 0;
            if (out) { i += Occluders::kRun - 1; continue; }
        }
        const Triangle& t = occluders.triangles_[i];
        Point p[3];
        int left = 0, right = 0, under = 0, over = 0, behind = 0;
        for (size_t k = 0; k < 3; k++) {
            const float *v = &t[k * 3], w = m.at(3, 0) * v[0] + m.at(3, 1) * v[1] + m.at(3, 2) * v[2] + m.at(3, 3);
            p[k] = {m.at(0, 0) * v[0] + m.at(0, 1) * v[1] + m.at(0, 2) * v[2] + m.at(0, 3), m.at(1, 0) * v[0] + m.at(1, 1) * v[1] + m.at(1, 2) * v[2] + m.at(1, 3), w};
            left += p[k].x < -w; right += p[k].x > w; under += p[k].y < -w; over += p[k].y > w; behind += w < kNear;
        }
        if (left == 3 || right == 3 || under == 3 || over == 3 || behind == 3) continue;
        if (!behind) { triangle(p[0], p[1], p[2]); continue; }
        Point cut[4];
        int n = 0;
        for (size_t k = 0; k < 3; k++) {
            const Point &a = p[k], &b = p[(k + 1) % 3];
            if (a.w >= kNear) cut[n++] = a;
            if ((a.w >= kNear) != (b.w >= kNear)) {
                const float s = (kNear - a.w) / (b.w - a.w);
                cut[n++] = {a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, kNear};
            }
        }
        for (int k = 2; k < n; k++) triangle(cut[0], cut[k - 1], cut[k]);
    }
    for (int by = 0; by < kBlocks; by++)
        for (int bx = 0; bx < kBlocks; bx++) {
            float far = 1e9f;
            for (int y = 0; y < kBlock; y++)
                for (int x = 0; x < kBlock; x++) far = std::min(far, depth_[size_t(by * kBlock + y) * kSize + size_t(bx * kBlock + x)]);
            blocks_[size_t(by) * kBlocks + size_t(bx)] = far;
        }
}

void OcclusionView::triangle(Point a, Point b, Point c) {
    for (Point* p : {&a, &b, &c}) {
        const float r = 1 / p->w;
        *p = {(p->x * r * 0.5f + 0.5f) * kSize, (p->y * r * 0.5f + 0.5f) * kSize, r};
    }
    float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (area < 0) std::swap(b, c), area = -area;
    if (area < 1e-6f) return;
    // 1 / w is flat across the picture; each texel gets the farthest the triangle is within it.
    const float dx = ((b.w - a.w) * (c.y - a.y) - (c.w - a.w) * (b.y - a.y)) / area, dy = ((c.w - a.w) * (b.x - a.x) - (b.w - a.w) * (c.x - a.x)) / area;
    const float base = a.w - dx * a.x - dy * a.y - 0.5f * (std::abs(dx) + std::abs(dy));
    const Point* p[3] = {&a, &b, &c};
    const int y0 = std::max(0, int(std::ceil(std::max(std::min({a.y, b.y, c.y}), 0.0f) - 0.5f))), y1 = std::min(kSize - 1, int(std::floor(std::min(std::max({a.y, b.y, c.y}), float(kSize)) - 0.5f)));
    for (int y = y0; y <= y1; y++) {
        const float cy = float(y) + 0.5f;
        float from = 0.5f, to = kSize - 0.5f;
        for (int e = 0; e < 3; e++) { // inside: left of each edge
            const Point &s = *p[e], &t = *p[(e + 1) % 3];
            const float h = t.y - s.y;
            if (std::abs(h) < 1e-6f) continue;
            const float x = s.x + (t.x - s.x) * (cy - s.y) / h;
            if (h > 0) to = std::min(to, x + 0.01f);
            else from = std::max(from, x - 0.01f);
        }
        const int x0 = int(std::ceil(from - 0.5f)), x1 = int(std::floor(to - 0.5f));
        float* row = &depth_[size_t(y) * kSize];
        const float start = base + dy * cy + dx * 0.5f;
        for (int x = x0; x <= x1; x++) row[x] = std::max(row[x], start + dx * float(x));
    }
}

bool OcclusionView::hides(const gr::Vec3& middle, const gr::Vec3 (&half)[3]) const {
    float at[3], step[3][3]; // x, y, w of the middle and the half edges
    for (int k = 0; k < 3; k++) {
        const int row = k == 2 ? 3 : k;
        at[k] = matrix_.at(row, 0) * middle.x + matrix_.at(row, 1) * middle.y + matrix_.at(row, 2) * middle.z + matrix_.at(row, 3);
        for (int h = 0; h < 3; h++) step[h][k] = matrix_.at(row, 0) * half[h].x + matrix_.at(row, 1) * half[h].y + matrix_.at(row, 2) * half[h].z;
    }
    const float nearest = at[2] - std::abs(step[0][2]) - std::abs(step[1][2]) - std::abs(step[2][2]);
    if (nearest < kNear) return false;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int corner = 0; corner < 8; corner++) {
        const float a = corner & 1 ? 1.0f : -1.0f, b = corner & 2 ? 1.0f : -1.0f, c = corner & 4 ? 1.0f : -1.0f;
        const float r = 1 / (at[2] + a * step[0][2] + b * step[1][2] + c * step[2][2]);
        const float x = (at[0] + a * step[0][0] + b * step[1][0] + c * step[2][0]) * r, y = (at[1] + a * step[0][1] + b * step[1][1] + c * step[2][1]) * r;
        x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
    }
    // A texel more on each side: a wall covers a texel when it covers its middle.
    auto texel = [](float v) { return std::clamp((v * 0.5f + 0.5f) * kSize, -4.0f, float(kSize + 4)); };
    const int left = std::max(0, int(std::floor(texel(x0))) - 1), right = std::min(kSize - 1, int(std::floor(texel(x1))) + 1);
    const int low = std::max(0, int(std::floor(texel(y0))) - 1), high = std::min(kSize - 1, int(std::floor(texel(y1))) + 1);
    if (left > right || low > high) return false; // (off the picture: the frustum's to say)
    const float r = 1 / std::max(nearest * 0.998f - 0.02f, kNear); // what lies on a wall is not hidden by it
    for (int by = low / kBlock; by <= high / kBlock; by++)
        for (int bx = left / kBlock; bx <= right / kBlock; bx++) {
            if (blocks_[size_t(by) * kBlocks + size_t(bx)] > r) continue;
            for (int y = std::max(low, by * kBlock); y <= std::min(high, by * kBlock + kBlock - 1); y++)
                for (int x = std::max(left, bx * kBlock); x <= std::min(right, bx * kBlock + kBlock - 1); x++)
                    if (depth_[size_t(y) * kSize + size_t(x)] <= r) return false;
        }
    return true;
}

} // namespace iso
