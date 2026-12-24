// A picture from inside a level, drawn on the CPU: a check of geometry, UVs, textures and tints before the renderer.
#include "formats/materials.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <thread>

using namespace iso;

namespace {
using V3 = std::array<float, 3>;
V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
struct Corner { V3 p; float u, v; };                       // in the camera's space
struct Triangle { std::array<float, 3> x, y, w, u, v; float lit; int material; }; // u and v over depth
template <typename F> void parallel(int parts, F f) {
    std::vector<std::thread> threads;
    for (int i = 0; i < parts; i++) threads.emplace_back(f, i);
    for (auto& t : threads) t.join();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 6) return std::fprintf(stderr, "level_view <level folder> <out.ppm> <x> <z> <heading degrees> [eye height | auto] [pitch]\n"), 2;
    const std::filesystem::path folder = argv[1], global = folder / "../../global/world";
    const float ex = std::strtof(argv[3], nullptr), ez = std::strtof(argv[4], nullptr), turn = std::strtof(argv[5], nullptr) * 0.0174533f;
    const Level level = load_level(folder);
    const Materials mats = load_materials(folder);
    const TexturePack own = load_textures(folder / "renderable/level_texture_headers.all.bin", folder / "renderable/level_textures.all.pak");
    const TexturePack shared = load_textures(global / "global_textures_headers.all.bin", global / "global_textures.all.pak");

    struct Part { const Placement* place; int model, material; };
    std::vector<Part> parts;
    std::vector<char> needed(level.submeshes.size());
    for (const Placement& p : level.placements) {
        if (p.cull & 4) continue; // not rendered
        for (int k = 0; k < p.count; k++) {
            const Renderable& r = level.renderables[size_t(p.first + k)];
            if (r.model < 0 || r.material < 0) continue;
            const Shader& s = mats.shaders[size_t(mats.materials[size_t(r.material)].shader)];
            if (s.family != 17 || (s.features & (1u << 4 | 1u << 6))) continue; // solid surfaces alone, not the blended
            parts.push_back({&p, r.model, r.material});
            needed[size_t(r.model)] = 1;
        }
    }
    const int workers = 4;
    std::vector<Mesh> meshes(level.submeshes.size());
    parallel(workers, [&](int w) {
        for (size_t i = size_t(w); i < meshes.size(); i += workers)
            if (needed[i]) meshes[i] = decode(level.submeshes[i], level.formats[level.submeshes[i].format]);
    });
    auto world = [](const Placement& p, V3 v) {
        V3 o;
        for (size_t a = 0; a < 3; a++) o[a] = v[0] * p.transform[a] + v[1] * p.transform[4 + a] + v[2] * p.transform[8 + a] + p.transform[12 + a];
        return o;
    };

    // The heights of what is over and under the eye's place: the lowest floor with 2.2 m free above it.
    float ey = 0;
    if (argc > 6 && std::string(argv[6]) != "auto") ey = std::strtof(argv[6], nullptr);
    else {
        std::vector<float> heights;
        for (const Part& part : parts) {
            const Mesh& m = meshes[size_t(part.model)];
            for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
                V3 v[3];
                for (size_t c = 0; c < 3; c++) v[c] = world(*part.place, m.positions[m.indices[t + c]]);
                const float d = (v[1][0] - v[0][0]) * (v[2][2] - v[0][2]) - (v[2][0] - v[0][0]) * (v[1][2] - v[0][2]);
                if (std::abs(d) < 1e-9f) continue;
                const float b = ((ex - v[0][0]) * (v[2][2] - v[0][2]) - (v[2][0] - v[0][0]) * (ez - v[0][2])) / d;
                const float c = ((v[1][0] - v[0][0]) * (ez - v[0][2]) - (ex - v[0][0]) * (v[1][2] - v[0][2])) / d;
                if (b >= 0 && c >= 0 && b + c <= 1) heights.push_back(v[0][1] + b * (v[1][1] - v[0][1]) + c * (v[2][1] - v[0][1]));
            }
        }
        std::sort(heights.begin(), heights.end());
        bool found = false;
        for (size_t i = 0; i + 1 < heights.size() && !found; i++)
            if (heights[i + 1] - heights[i] > 2.2f && heights[i + 1] - heights[i] < 12) { ey = heights[i] + 1.65f; found = true; }
        if (!found) throw std::runtime_error("no floor there");
        std::printf("floor at %.2f\n", ey - 1.65f);
    }

    const int W = 1280, H = 720;
    const float pitch = argc > 7 ? std::strtof(argv[7], nullptr) * 0.0174533f : 0, focal = float(H) / 2 / std::tan(0.61f);
    const V3 eye{ex, ey, ez}, ahead{std::sin(turn) * std::cos(pitch), std::sin(pitch), std::cos(turn) * std::cos(pitch)};
    const V3 right{std::cos(turn), 0, -std::sin(turn)}, up = cross(ahead, right);
    std::vector<std::vector<Triangle>> made(workers);
    parallel(workers, [&](int w) {
        for (size_t i = size_t(w); i < parts.size(); i += workers) {
            const Part& part = parts[i];
            const Mesh& m = meshes[size_t(part.model)];
            if (m.uvs.size() != m.positions.size()) continue;
            for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
                Corner c[3];
                V3 at[3];
                for (size_t k = 0; k < 3; k++) {
                    at[k] = world(*part.place, m.positions[m.indices[t + k]]);
                    const V3 r = sub(at[k], eye);
                    c[k] = {{dot(r, right), dot(r, up), dot(r, ahead)}, m.uvs[m.indices[t + k]][0], m.uvs[m.indices[t + k]][1]};
                }
                const float near = 0.05f;
                std::vector<Corner> poly;
                for (size_t k = 0; k < 3; k++) {
                    const Corner &a = c[k], &b = c[(k + 1) % 3];
                    if (a.p[2] >= near) poly.push_back(a);
                    if ((a.p[2] >= near) != (b.p[2] >= near)) {
                        const float f = (near - a.p[2]) / (b.p[2] - a.p[2]);
                        poly.push_back({{a.p[0] + f * (b.p[0] - a.p[0]), a.p[1] + f * (b.p[1] - a.p[1]), near}, a.u + f * (b.u - a.u), a.v + f * (b.v - a.v)});
                    }
                }
                if (poly.size() < 3) continue;
                const V3 n = cross(sub(at[1], at[0]), sub(at[2], at[0]));
                const float len = std::sqrt(dot(n, n));
                if (len < 1e-12f) continue;
                const V3 to = sub(eye, at[0]);
                const float away = std::sqrt(dot(to, to));
                const float lit = (0.25f + 0.75f * std::abs(dot(n, to)) / (len * std::max(away, 0.01f))) / (1 + 0.004f * away * away); // a lamp at the eye
                for (size_t k = 1; k + 1 < poly.size(); k++) {
                    Triangle tri;
                    const Corner* q[3] = {&poly[0], &poly[k], &poly[k + 1]};
                    for (size_t j = 0; j < 3; j++) {
                        tri.w[j] = 1 / q[j]->p[2];
                        tri.x[j] = float(W) / 2 + q[j]->p[0] * focal * tri.w[j];
                        tri.y[j] = float(H) / 2 - q[j]->p[1] * focal * tri.w[j];
                        tri.u[j] = q[j]->u * tri.w[j]; tri.v[j] = q[j]->v * tri.w[j];
                    }
                    if (std::max({tri.x[0], tri.x[1], tri.x[2]}) < 0 || std::min({tri.x[0], tri.x[1], tri.x[2]}) > W) continue;
                    if (std::max({tri.y[0], tri.y[1], tri.y[2]}) < 0 || std::min({tri.y[0], tri.y[1], tri.y[2]}) > H) continue;
                    tri.lit = lit; tri.material = part.material;
                    made[size_t(w)].push_back(tri);
                }
            }
        }
    });

    struct Seen { float w = 0, u = 0, v = 0, lit = 0; int material = -1; };
    std::vector<Seen> seen(size_t(W) * H);
    parallel(workers, [&](int band) {
        for (const auto& list : made)
            for (const Triangle& t : list) {
                const float area = (t.x[1] - t.x[0]) * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * (t.y[1] - t.y[0]);
                if (std::abs(area) < 1e-9f) continue;
                const int y0 = std::max(band * H / workers, int(std::max(0.0f, std::min({t.y[0], t.y[1], t.y[2]}))));
                const int y1 = std::min((band + 1) * H / workers - 1, int(std::min(float(H), std::max({t.y[0], t.y[1], t.y[2]}))));
                const int x0 = int(std::max(0.0f, std::min({t.x[0], t.x[1], t.x[2]}))), x1 = std::min(W - 1, int(std::min(float(W), std::max({t.x[0], t.x[1], t.x[2]}))));
                for (int y = y0; y <= y1; y++)
                    for (int x = x0; x <= x1; x++) {
                        const float px = float(x) + 0.5f - t.x[0], py = float(y) + 0.5f - t.y[0];
                        const float b = (px * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * py) / area, c = ((t.x[1] - t.x[0]) * py - px * (t.y[1] - t.y[0])) / area;
                        if (b < 0 || c < 0 || b + c > 1) continue;
                        const float a = 1 - b - c, w = a * t.w[0] + b * t.w[1] + c * t.w[2];
                        Seen& s = seen[size_t(y) * W + size_t(x)];
                        if (w <= s.w) continue;
                        s = {w, (a * t.u[0] + b * t.u[1] + c * t.u[2]) / w, (a * t.v[0] + b * t.v[1] + c * t.v[2]) / w, t.lit, t.material};
                    }
            }
    });

    std::map<int, Pixels> pictures;
    for (const Seen& s : seen) if (s.material >= 0) pictures[s.material];
    std::vector<int> list;
    for (auto& [m, p] : pictures) list.push_back(m);
    parallel(workers, [&](int w) {
        for (size_t i = size_t(w); i < list.size(); i += workers)
            if (const TextureRef* r = mats.texture(size_t(list[i]), 1)) {
                const TexturePack& pack = r->source ? shared : own;
                pictures.at(list[i]) = decode_top(pack, pack.textures[size_t(r->index)]);
            }
    });
    size_t drawn = 0, plain = 0, tinted = 0, scaled = 0;
    for (int m : list) { tinted += mats.parameter(size_t(m), 7, 3) != nullptr; scaled += mats.parameter(size_t(m), 6, 1) != nullptr; }
    std::vector<uint8_t> out(seen.size() * 3);
    for (size_t i = 0; i < seen.size(); i++) {
        const Seen& s = seen[i];
        if (s.material < 0) continue;
        drawn++;
        const Pixels& p = pictures.at(s.material);
        const float* tint = mats.parameter(size_t(s.material), 7, 3);
        const float* scale = mats.parameter(size_t(s.material), 6, 1);
        const float u = s.u * (scale ? *scale : 1), v = s.v * (scale ? *scale : 1);
        size_t texel = 0;
        if (p.rgba.empty()) plain++;
        else texel = (std::min(size_t((v - std::floor(v)) * float(p.height)), size_t(p.height - 1)) * p.width + std::min(size_t((u - std::floor(u)) * float(p.width)), size_t(p.width - 1))) * 4;
        for (size_t k = 0; k < 3; k++) {
            float x = p.rgba.empty() ? 0.5f : std::pow(float(p.rgba[texel + k]) / 255, 2.2f);
            x *= (tint ? std::clamp(tint[k], 0.0f, 4.0f) : 1) * s.lit * 2;
            out[i * 3 + k] = uint8_t(std::pow(std::clamp(x, 0.0f, 1.0f), 1 / 2.2f) * 255);
        }
    }
    std::printf("eye %.1f %.1f %.1f; parts %zu, materials seen %zu (tint %zu, UV scale %zu), pixels drawn %.1f%%, without a texture %.1f%%\n", double(ex), double(ey), double(ez),
                parts.size(), list.size(), tinted, scaled, 100.0 * double(drawn) / double(seen.size()), 100.0 * double(plain) / double(seen.size()));
    std::ofstream file(argv[2], std::ios::binary);
    file << "P6\n" << W << " " << H << "\n255\n";
    file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
} catch (const std::exception& e) {
    return std::fprintf(stderr, "level_view: %s\n", e.what()), 1;
}
