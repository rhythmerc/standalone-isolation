// Reads a level and says whether its parts agree with each other; with a second argument, a plan of it as a PPM.
#include "formats/level.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>

using namespace iso;

int main(int argc, char** argv) try {
    if (argc < 2) return std::fprintf(stderr, "level_check <level folder> [plan.ppm]\n"), 2;
    const Level level = load_level(argv[1]);
    size_t with_data = 0, outside = 0, bad_index = 0, failed = 0, bad_normal = 0, normals = 0, triangles = 0;
    std::map<std::string, size_t> errors;
    std::vector<Mesh> meshes(level.submeshes.size());
    for (size_t i = 0; i < meshes.size(); i++) {
        const Submesh& s = level.submeshes[i];
        if (s.data.empty()) continue;
        with_data++;
        try { meshes[i] = decode(s, level.formats[s.format]); }
        catch (const std::exception& e) { failed++; errors[e.what()]++; continue; }
        const Mesh& m = meshes[i];
        triangles += m.indices.size() / 3;
        bool out = false, over = false;
        for (const auto& p : m.positions)
            for (int k = 0; k < 3; k++) {
                const float slack = 0.01f + 0.002f * (s.max[k] - s.min[k]);
                out |= !(p[k] >= s.min[k] - slack && p[k] <= s.max[k] + slack);
            }
        for (uint16_t x : m.indices) over |= x >= m.positions.size();
        for (const auto& n : m.normals) { normals++; bad_normal += std::abs(std::hypot(n[0], n[1], n[2]) - 1) > 0.05f; }
        outside += out;
        bad_index += over;
    }
    std::printf("submeshes %zu, with data %zu, not decoded %zu, outside their bounds %zu, bad indices %zu, triangles %zu\n",
                level.submeshes.size(), with_data, failed, outside, bad_index, triangles);
    std::printf("normals %zu, not unit length %zu\n", normals, bad_normal);
    for (const auto& [what, n] : errors) std::printf("  %zu: %s\n", n, what.c_str());

    size_t drawn = 0, empty = 0, bad_range = 0, bad_model = 0, global = 0, row = 0, column = 0;
    for (const Placement& p : level.placements) {
        if (p.count <= 0) { empty++; continue; }
        if (p.first < 0 || size_t(p.first) + size_t(p.count) > level.renderables.size()) { bad_range++; continue; }
        drawn++;
        row += p.transform[3] == 0 && p.transform[7] == 0 && p.transform[11] == 0 && p.transform[15] == 1;
        column += p.transform[12] == 0 && p.transform[13] == 0 && p.transform[14] == 0 && p.transform[15] == 1;
        for (int k = 0; k < p.count; k++) {
            const Renderable& r = level.renderables[size_t(p.first + k)];
            global += r.model_source != 0;
            bad_model += r.model_source == 0 && (r.model < 0 || size_t(r.model) >= level.submeshes.size());
        }
    }
    std::printf("placements %zu: drawn %zu, without renderables %zu, bad ranges %zu, bad models %zu, models elsewhere %zu\n",
                level.placements.size(), drawn, empty, bad_range, bad_model, global);
    std::printf("translation in elements 12-14: %zu, in 3/7/11: %zu\n", row, column);
    if (argc < 3) return 0;

    // The plan: every placed triangle from above, by height, the middle 98%% of the placements.
    const bool last = row >= column;
    auto place = [&](const Placement& p, const std::array<float, 3>& v) {
        std::array<float, 3> o{};
        for (int a = 0; a < 3; a++)
            o[a] = last ? v[0] * p.transform[a] + v[1] * p.transform[4 + a] + v[2] * p.transform[8 + a] + p.transform[12 + a]
                        : v[0] * p.transform[a * 4] + v[1] * p.transform[a * 4 + 1] + v[2] * p.transform[a * 4 + 2] + p.transform[a * 4 + 3];
        return o;
    };
    std::vector<float> axis[3];
    for (const Placement& p : level.placements)
        if (p.count > 0) { const auto o = place(p, {0, 0, 0}); for (int k = 0; k < 3; k++) axis[k].push_back(o[k]); }
    float lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
        std::sort(axis[k].begin(), axis[k].end());
        lo[k] = axis[k][axis[k].size() / 100]; hi[k] = axis[k][axis[k].size() * 99 / 100];
        std::printf("axis %d: %.1f to %.1f m\n", k, lo[k], hi[k]);
    }
    const int size = 1400;
    const float scale = (size - 40) / std::max(hi[0] - lo[0], hi[2] - lo[2]);
    std::vector<float> top(size_t(size) * size, -1e9f), shade(size_t(size) * size, 0);
    for (const Placement& p : level.placements) {
        if (p.count <= 0 || p.first < 0 || size_t(p.first + p.count) > level.renderables.size() || (p.cull & 4)) continue;
        for (int k = 0; k < p.count; k++) {
            const Renderable& r = level.renderables[size_t(p.first + k)];
            if (r.model_source != 0 || r.model < 0 || size_t(r.model) >= meshes.size()) continue;
            if (level.submeshes[size_t(r.model)].flags & (1u << 9 | 1u << 6)) continue; // occluders, shadow meshes
            const Mesh& m = meshes[size_t(r.model)];
            for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
                std::array<float, 3> v[3];
                bool ok = true;
                for (int c = 0; c < 3; c++) { ok &= m.indices[t + c] < m.positions.size(); if (ok) v[c] = place(p, m.positions[m.indices[t + c]]); }
                if (!ok) continue;
                float x[3], z[3];
                for (int c = 0; c < 3; c++) { x[c] = 20 + (v[c][0] - lo[0]) * scale; z[c] = 20 + (v[c][2] - lo[2]) * scale; }
                const float area = (x[1] - x[0]) * (z[2] - z[0]) - (x[2] - x[0]) * (z[1] - z[0]);
                if (std::abs(area) < 1e-6f) continue;
                std::array<float, 3> e, f;
                for (int a = 0; a < 3; a++) { e[a] = v[1][a] - v[0][a]; f[a] = v[2][a] - v[0][a]; }
                const float nx = e[1] * f[2] - e[2] * f[1], ny = e[2] * f[0] - e[0] * f[2], nz = e[0] * f[1] - e[1] * f[0];
                const float lit = 0.25f + 0.75f * std::abs(ny) / std::max(1e-9f, std::sqrt(nx * nx + ny * ny + nz * nz));
                const int x0 = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]})))), x1 = std::min(size - 1, int(std::ceil(std::max({x[0], x[1], x[2]}))));
                const int z0 = std::max(0, int(std::floor(std::min({z[0], z[1], z[2]})))), z1 = std::min(size - 1, int(std::ceil(std::max({z[0], z[1], z[2]}))));
                for (int j = z0; j <= z1; j++)
                    for (int i = x0; i <= x1; i++) {
                        const float px = i + 0.5f, pz = j + 0.5f;
                        const float b = ((px - x[0]) * (z[2] - z[0]) - (x[2] - x[0]) * (pz - z[0])) / area;
                        const float c = ((x[1] - x[0]) * (pz - z[0]) - (px - x[0]) * (z[1] - z[0])) / area;
                        if (b < 0 || c < 0 || b + c > 1) continue;
                        const float y = v[0][1] + b * e[1] + c * f[1];
                        const float cut = lo[1] + 0.6f * (hi[1] - lo[1]); // the roofs left off
                        const size_t at = size_t(j) * size + size_t(i);
                        if (y < cut && y > top[at]) { top[at] = y; shade[at] = lit; }
                    }
            }
        }
    }
    std::ofstream out(argv[2], std::ios::binary);
    out << "P6\n" << size << " " << size << "\n255\n";
    for (size_t i = 0; i < top.size(); i++) {
        const float h = std::clamp((top[i] - lo[1]) / std::max(0.1f, hi[1] - lo[1]) / 0.6f, 0.0f, 1.0f);
        const float g = top[i] < -1e8f ? 0 : shade[i] * (0.3f + 0.7f * h) * 255;
        const char c[3] = {char(uint8_t(g)), char(uint8_t(g)), char(uint8_t(g * 0.95f))};
        out.write(c, 3);
    }
} catch (const std::exception& e) {
    return std::fprintf(stderr, "level_check: %s\n", e.what()), 1;
}
