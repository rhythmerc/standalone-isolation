// Reads a level's textures and materials and says whether they agree; with a second argument, its most drawn diffuse
// textures side by side as a PPM.
#include "formats/materials.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>

using namespace iso;

int main(int argc, char** argv) try {
    if (argc < 2) return std::fprintf(stderr, "material_check <level folder> [sheet.ppm]\n"), 2;
    const std::filesystem::path folder = argv[1], global = folder / "../../global/world";
    const Level level = load_level(folder);
    const Materials mats = load_materials(folder);
    const TexturePack own = load_textures(folder / "renderable/level_texture_headers.all.bin", folder / "renderable/level_textures.all.pak");
    const TexturePack shared = load_textures(global / "global_textures_headers.all.bin", global / "global_textures.all.pak");
    for (const TexturePack* pack : {&own, &shared}) {
        size_t images = 0, wrong = 0, none = 0;
        std::map<int, size_t> formats;
        for (const Texture& t : pack->textures) {
            formats[int(t.format)]++;
            none += !t.small.length && !t.large.length;
            for (const Image* i : {&t.small, &t.large}) {
                if (!i->length) continue;
                images++;
                if (image_bytes(t, *i) != i->length && wrong++ < 5)
                    std::printf("  size: %s format %d %ux%ux%u mips %u state %x: %zu, stored %llu\n", t.name.c_str(), int(t.format), i->width,
                                i->height, i->depth, i->mips, t.state, image_bytes(t, *i), static_cast<unsigned long long>(i->length));
            }
        }
        std::printf("%s: textures %zu, images %zu, of another size than stored %zu, without a picture %zu; formats", pack == &own ? "level" : "global",
                    pack->textures.size(), images, wrong, none);
        for (auto [f, n] : formats) std::printf(" %d:%zu", f, n);
        std::printf("\n");
    }
    size_t refs = 0, bad = 0, bad_shader = 0;
    for (const Material& m : mats.materials) {
        bad_shader += m.shader < 0 || size_t(m.shader) >= mats.shaders.size();
        for (const TextureRef& r : m.textures) {
            refs++;
            bad += r.index < 0 || (r.source != 0 && r.source != 2) || size_t(r.index) >= (r.source ? shared : own).textures.size();
        }
    }
    std::printf("materials %zu, shaders %zu, without a shader %zu; texture references %zu, bad %zu\n", mats.materials.size(), mats.shaders.size(), bad_shader, refs, bad);

    std::map<int, std::array<size_t, 2>> families; // drawn parts by shader family: all, with a diffuse texture
    std::map<std::pair<int, int>, size_t> used;
    size_t bad_material = 0;
    for (const Placement& p : level.placements)
        for (int k = 0; k < p.count; k++) {
            const Renderable& r = level.renderables[size_t(p.first + k)];
            if (r.material < 0 || size_t(r.material) >= mats.materials.size()) { bad_material++; continue; }
            const int shader = mats.materials[size_t(r.material)].shader;
            if (shader < 0 || size_t(shader) >= mats.shaders.size()) continue;
            auto& f = families[mats.shaders[size_t(shader)].family];
            f[0]++;
            if (const TextureRef* t = mats.texture(size_t(r.material), 1)) { f[1]++; used[{t->source, t->index}]++; }
        }
    std::printf("drawn parts without a material: %zu; by shader family (all, with a texture in slot 1):\n ", bad_material);
    for (auto& [f, n] : families) std::printf(" %d: %zu, %zu;", f, n[0], n[1]);
    std::printf("\n");
    if (argc < 3) return 0;

    std::vector<std::pair<size_t, std::pair<int, int>>> order;
    for (auto& [t, n] : used) order.push_back({n, t});
    std::sort(order.rbegin(), order.rend());
    const uint32_t cell = 150, across = 8;
    std::vector<uint8_t> sheet(size_t(cell * across) * cell * across * 3, 40);
    for (size_t i = 0, at = 0; i < order.size() && at < across * across; i++) {
        const TexturePack& pack = order[i].second.first ? shared : own;
        const Pixels px = decode_top(pack, pack.textures[size_t(order[i].second.second)]);
        if (px.rgba.empty()) continue;
        for (uint32_t y = 0; y < cell - 4; y++)
            for (uint32_t x = 0; x < cell - 4; x++) {
                const size_t from = (size_t(y) * px.height / (cell - 4) * px.width + size_t(x) * px.width / (cell - 4)) * 4;
                std::copy_n(&px.rgba[from], 3, &sheet[((at / across * cell + y) * size_t(cell * across) + at % across * cell + x) * 3]);
            }
        at++;
    }
    std::ofstream out(argv[2], std::ios::binary);
    out << "P6\n" << cell * across << " " << cell * across << "\n255\n";
    out.write(reinterpret_cast<const char*>(sheet.data()), std::streamsize(sheet.size()));
} catch (const std::exception& e) {
    return std::fprintf(stderr, "material_check: %s\n", e.what()), 1;
}
