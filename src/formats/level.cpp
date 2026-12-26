#include "formats/level.h"
#include "formats/reader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace iso {
namespace {

std::string text_at(const Bytes& bytes, size_t start, size_t size, uint32_t offset) {
    if (offset >= size) throw std::runtime_error("a name outside the name table");
    const char* first = reinterpret_cast<const char*>(bytes.data() + start + offset);
    return std::string(first, strnlen(first, size - offset));
}

size_t type_size(uint32_t type) {
    switch (type) {
    case 1: case 5: case 6: case 7: case 9: case 10: case 12: case 14: case 15: case 16: case 18: return 4;
    case 2: case 8: case 11: case 13: case 17: return 8;
    case 3: return 12;
    case 4: return 16;
    }
    throw std::runtime_error("unknown vertex type " + std::to_string(type));
}

std::array<float, 4> component(Reader& in, uint32_t type) {
    std::array<float, 4> v{};
    const size_t end = in.at + type_size(type);
    switch (type) {
    case 1: case 2: case 3: case 4: for (uint32_t i = 0; i < type; i++) v[i] = in.get<float>(); break;
    case 5: case 9: for (float& x : v) x = in.get<uint8_t>() / 255.0f; if (type == 5) std::swap(v[0], v[2]); break;
    case 6: for (float& x : v) x = in.get<uint8_t>(); break;
    case 7: case 8: for (uint32_t i = 0; i < (type - 6) * 2; i++) v[i] = in.get<int16_t>(); break;
    case 10: case 11: for (uint32_t i = 0; i < (type - 9) * 2; i++) v[i] = in.get<int16_t>() / 32767.0f; break;
    case 12: case 13: for (uint32_t i = 0; i < (type - 11) * 2; i++) v[i] = in.get<uint16_t>() / 65535.0f; break;
    case 15: for (int i = 0; i < 3; i++) v[i] = (in.get<uint8_t>() - 128.0f) / 127.0f; break; // three biased bytes
    default: throw std::runtime_error("vertex type not read yet: " + std::to_string(type));
    }
    in.at = end;
    return v;
}

} // namespace

Bytes read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    Bytes bytes(size_t(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return bytes;
}

Level load_level(const std::filesystem::path& folder) {
    Level level;

    const Bytes header = read_file(folder / "renderable/models_level.bin");
    Reader in{header};
    if (in.get<uint32_t>() != 0x42444D58) throw std::runtime_error("models_level.bin: not XMDB");
    const uint32_t count = in.get<uint32_t>();
    in.skip(4);
    level.formats.resize(in.get<uint32_t>());
    for (VertexFormat& format : level.formats) {
        for (;;) {
            Attribute a;
            a.stream = in.get<uint32_t>();
            in.skip(4);
            a.type = in.get<uint32_t>();
            a.usage = in.get<uint32_t>();
            a.index = in.get<uint32_t>();
            in.skip(4);
            if (a.stream == 0xFF) break; // the indices, always last
            format.push_back(a);
        }
    }
    const uint32_t names_size = in.get<uint32_t>();
    const size_t names = in.at;
    in.skip(names_size);
    level.submeshes.resize(count);
    std::vector<std::array<uint32_t, 2>> bones(count); // where in the list of bones, how many
    for (size_t i = 0; i < count; i++) {
        Submesh& s = level.submeshes[i];
        s.model = text_at(header, names, names_size, in.get<uint32_t>());
        in.skip(4);
        s.name = text_at(header, names, names_size, in.get<uint32_t>());
        in.skip(4);
        for (float& x : s.min) x = in.get<float>();
        s.lod_min = in.get<float>();
        for (float& x : s.max) x = in.get<float>();
        s.lod_max = in.get<float>();
        s.next_model = in.get<int32_t>();
        s.next_lod = in.get<int32_t>();
        s.material = in.get<int32_t>();
        s.flags = in.get<uint32_t>();
        in.skip(12); // collision proxy, unknown, weighted collision
        bones[i][0] = in.get<uint32_t>();
        s.format = in.get<uint16_t>();
        in.skip(4); // the partial format, unknown
        s.scale = in.get<uint16_t>();
        in.skip(2); // morph targets
        s.vertices = in.get<uint16_t>();
        s.indices = in.get<uint16_t>();
        bones[i][1] = in.get<uint16_t>();
        if (s.format >= level.formats.size()) throw std::runtime_error("a submesh without a vertex format");
    }

    const uint32_t listed = in.get<uint32_t>();
    for (size_t i = 0; i < count; i++) {
        const auto [first, many] = bones[i];
        if (!many) continue;
        if (first > listed || many > listed - first || in.at + listed > header.size()) throw std::runtime_error("models_level.bin: bones outside the list");
        level.submeshes[i].bones.assign(header.begin() + ptrdiff_t(in.at + first), header.begin() + ptrdiff_t(in.at + first + many));
    }

    const Bytes pak = read_file(folder / "renderable/level_models.pak");
    Reader p{pak, 16};
    const uint32_t entries = p.big();
    const size_t content = 32 + size_t(entries) * 48;
    for (uint32_t i = 0; i < entries; i++) {
        p.at = 32 + size_t(i) * 48 + 16;
        const size_t base = content + p.big();
        p.skip(12);
        if (p.big() == 0xFFFFFFFF) continue;
        Reader e{pak, base + 4};
        const uint32_t parts = e.big();
        e.skip(16);
        for (uint32_t k = 0; k < parts; k++) {
            const uint32_t index = e.big();
            const size_t start = base + e.big(), length = e.big();
            e.skip(4);
            if (index >= count || start > pak.size() || length > pak.size() - start)
                throw std::runtime_error("level_models.pak: a part outside the file");
            level.submeshes[index].data.assign(pak.begin() + ptrdiff_t(start), pak.begin() + ptrdiff_t(start + length));
        }
    }

    const Bytes reds = read_file(folder / "world/reds.bin");
    Reader r{reds};
    level.renderables.resize(r.get<uint32_t>());
    for (Renderable& x : level.renderables) {
        x.model_source = r.get<int32_t>();
        x.model = r.get<int32_t>();
        r.skip(1);
        x.material_source = r.get<int32_t>();
        x.material = r.get<int32_t>();
        r.skip(1);
        x.lod_first = r.get<int32_t>();
        x.lod_count = r.get<uint8_t>();
    }

    const Bytes movers = read_file(folder / "world/models.mvr");
    Reader m{movers, 4};
    level.placements.resize(m.get<uint32_t>());
    m.skip(8);
    if (m.get<uint32_t>() != 320) throw std::runtime_error("models.mvr: records are not 320 bytes");
    for (size_t i = 0; i < level.placements.size(); i++) {
        Placement& x = level.placements[i];
        m.at = 32 + i * 320;
        x.transform = m.get<std::array<float, 16>>();
        x.constants = m.get<std::array<uint8_t, 180>>();
        m.at = 32 + i * 320 + 244;
        x.first = m.get<int32_t>();
        x.count = m.get<int32_t>();
        x.number = m.get<uint32_t>();
        m.skip(12);
        x.cull = m.get<uint32_t>();
        m.skip(12);
        const auto tint = m.get<std::array<uint8_t, 4>>(); // sRGB, and flags
        for (size_t k = 0; k < 3; k++) x.emits.tint[k] = tint[k] <= 10 ? float(tint[k]) / 255 / 12.92f : std::pow((float(tint[k]) / 255 + 0.055f) / 1.055f, 2.4f);
        const float round = m.get<float>();
        x.emits.strength = m.get<float>(), x.emits.bounce = round * x.emits.strength;
        x.emits.flags = (tint[3] & 3u) | Emits::Known;
    }
    return level;
}

std::vector<std::array<float, 9>> load_occluders(const std::filesystem::path& folder) {
    const Bytes file = read_file(folder / "world/occluder_triangle_bvh.bin");
    Reader in{file};
    const uint32_t count = in.get<uint32_t>();
    in.skip(12); // nodes, nodes in use, depth: the tree is not needed
    if (count > file.size() / 48) throw std::runtime_error("occluder_triangle_bvh.bin: too short");
    std::vector<std::array<float, 9>> out(count);
    for (auto& t : out)
        for (size_t corner = 0; corner < 3; corner++) {
            for (size_t k = 0; k < 3; k++) t[corner * 3 + k] = in.get<float>();
            in.skip(4);
        }
    return out;
}

std::vector<Spot> load_spots(const std::filesystem::path& folder) {
    const Bytes file = read_file(folder / "world/state_0/nav_mesh");
    Reader in{file, 8 + 6 * 4}; // a version and a size, then Detour's tile
    const uint32_t polygons = in.get<uint32_t>(), vertices = in.get<uint32_t>();
    in.at = 108;
    if (vertices > file.size() / 12 || polygons > file.size() / 36) throw std::runtime_error("nav_mesh: too short");
    std::vector<std::array<float, 3>> points(vertices);
    for (auto& p : points) p = in.get<std::array<float, 3>>();
    std::vector<Spot> out;
    for (uint32_t i = 0; i < polygons; i++) {
        in.at = 108 + size_t(vertices) * 12 + size_t(i) * 36 + 4;
        const auto corners = in.get<std::array<uint16_t, 6>>();
        in.skip(12);
        const size_t count = in.get<uint8_t>();
        in.skip(3);
        const uint32_t area = in.get<uint32_t>();
        if ((area & 1) || (area >> 22 & 7) != 1 || count < 3 || count > 6) continue; // a link; the creature's; no ground
        Spot s{{0, 0, 0}, (area >> 20 & 3) == 0 ? 1.65f : (area >> 20 & 3) == 1 ? 1.0f : 0.5f};
        for (size_t k = 0; k < count; k++) for (size_t a = 0; a < 3; a++) s.floor[a] += points.at(corners[k])[a] / float(count);
        out.push_back(s);
    }
    return out;
}

Mesh decode(const Submesh& s, const VertexFormat& format) {
    Mesh mesh;
    if (s.data.empty()) return mesh;
    Reader in{s.data};
    uint32_t streams = 0;
    for (const Attribute& a : format) streams = std::max(streams, a.stream + 1);
    for (uint32_t stream = 0; stream < streams; stream++) {
        for (uint32_t v = 0; v < s.vertices; v++)
            for (const Attribute& a : format) {
                if (a.stream != stream) continue;
                if ((a.usage == 2 || a.usage == 3) && a.index == 0 && type_size(a.type) == 4) { // weights; bones
                    auto four = in.get<std::array<uint8_t, 4>>();
                    if (a.usage == 3) for (uint8_t& b : four) b = b < s.bones.size() ? s.bones[b] : 0;
                    (a.usage == 2 ? mesh.weights : mesh.bones).push_back(four);
                    continue;
                }
                const auto c = component(in, a.type);
                if (a.usage == 1 && a.index == 0) mesh.positions.push_back({c[0] * s.scale, c[1] * s.scale, c[2] * s.scale}), mesh.sides.push_back(c[3]);
                if (a.usage == 4 && a.index == 0) mesh.normals.push_back({c[0], c[1], c[2]});
                if (a.usage == 7 && a.index == 0) mesh.tangents.push_back({c[0], c[1], c[2]});
                if (a.usage == 10 && a.index == 0) mesh.colors.push_back({c[0], c[1], c[2], c[3]});
                if (a.usage == 6 && a.index == 0) mesh.uvs.push_back({c[0] * 16, c[1] * 16});
                if (a.usage == 6 && a.index == 2) mesh.lightmap.push_back({c[0], c[1]});
            }
        in.at = (in.at + 15) & ~size_t(15);
    }
    mesh.indices.resize(s.indices);
    for (uint16_t& i : mesh.indices) i = in.get<uint16_t>();
    return mesh;
}

} // namespace iso
