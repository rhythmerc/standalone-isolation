#include "formats/materials.h"
#include "formats/reader.h"

#define BCDEC_IMPLEMENTATION
#include "bcdec.h"

#include <algorithm>
#include <fstream>

namespace iso {
namespace {

// Bytes in a 4 x 4 block (compressed) or in a texel (negative).
int unit(TextureFormat f) {
    switch (f) {
    case TextureFormat::Bc1: case TextureFormat::Ctx1: return 8;
    case TextureFormat::Bc2: case TextureFormat::Bc3: case TextureFormat::Bc5: case TextureFormat::Bc6h: case TextureFormat::Bc7: return 16;
    case TextureFormat::Rgba32F: return -16;
    case TextureFormat::Rgba16: return -8;
    case TextureFormat::Bgra8: case TextureFormat::Bgrx8: return -4;
    case TextureFormat::Bgra4: case TextureFormat::R16F: return -2;
    case TextureFormat::A8: case TextureFormat::L8: return -1;
    default: return 0;
    }
}

void skip_states(Reader& in) { // a count, an index, then an id and a value each
    const uint8_t count = in.get<uint8_t>();
    in.skip(1 + size_t(count) * 6);
}

} // namespace

size_t image_bytes(const Texture& t, const Image& i) {
    const int u = unit(t.format);
    size_t total = 0, w = i.width, h = i.height, d = (t.state & 16) ? std::max<size_t>(i.depth, 1) : 1;
    for (int m = 0; m < i.mips; m++) {
        total += d * (u > 0 ? ((w + 3) / 4) * ((h + 3) / 4) * size_t(u) : w * h * size_t(-u));
        w = std::max<size_t>(w / 2, 1); h = std::max<size_t>(h / 2, 1); d = std::max<size_t>(d / 2, 1);
    }
    return total * ((t.state & 2) ? 6 : 1);
}

TexturePack load_textures(const std::filesystem::path& headers, const std::filesystem::path& pak) {
    TexturePack pack{pak, {}};
    const Bytes bin = read_file(headers);
    Reader in{bin, 4};
    pack.textures.resize(in.get<uint32_t>());
    const size_t records = size_t(in.get<uint32_t>()) + 12;
    for (Texture& t : pack.textures) t.name = in.text();
    in.at = records;
    for (Texture& t : pack.textures) {
        in.skip(4);
        t.format = TextureFormat(in.get<int32_t>());
        in.skip(8);
        for (Image* i : {&t.small, &t.large}) { i->width = in.get<uint16_t>(); i->height = in.get<uint16_t>(); i->depth = in.get<uint16_t>(); }
        t.small.mips = in.get<uint16_t>();
        t.large.mips = in.get<uint16_t>();
        t.state = in.get<uint32_t>();
        in.skip(12);
    }

    std::ifstream file(pak, std::ios::binary);
    Bytes head(32);
    if (!file.read(reinterpret_cast<char*>(head.data()), 32)) throw std::runtime_error("cannot read " + pak.string());
    Reader h{head, 12};
    const uint32_t count = h.big();
    const uint64_t content = 32 + uint64_t(count) * 48, size = std::filesystem::file_size(pak);
    if (content > size) throw std::runtime_error("a texture pak shorter than its headers");
    Bytes table(size_t(count) * 48);
    file.read(reinterpret_cast<char*>(table.data()), std::streamsize(table.size()));
    for (uint32_t i = 0; i < count; i++) {
        Reader e{table, size_t(i) * 48 + 8};
        const uint64_t length = e.big();
        e.skip(4);
        const uint64_t offset = content + e.big();
        const uint32_t streamed = e.big();
        e.skip(8);
        const uint32_t index = e.big() & 0xFFFF;
        if (index >= pack.textures.size() || offset + length > size) throw std::runtime_error("a texture outside its pak");
        Image& image = streamed == 1 ? pack.textures[index].large : pack.textures[index].small;
        image.offset = offset;
        image.length = length;
    }
    return pack;
}

Materials load_materials(const std::filesystem::path& folder) {
    Materials out;
    const Bytes pak = read_file(folder / "renderable/level_shaders_dx11.pak");
    Reader p{pak, 12};
    out.shaders.resize(p.get<uint32_t>());
    const size_t content = 32 + size_t(p.get<uint32_t>()) * 48;
    for (size_t i = 0; i < out.shaders.size(); i++) {
        p.at = 32 + i * 48 + 16;
        Reader s{pak, content + p.get<uint32_t>() + 8};
        const uint16_t samplers = s.get<uint16_t>();
        size_t constants[5];
        for (size_t& n : constants) n = s.get<uint32_t>(); // engine, vertex, pixel, hull, domain
        const uint16_t remaps = s.get<uint16_t>();
        s.skip(40);
        out.shaders[i].family = s.get<int16_t>();
        out.shaders[i].features = s.get<uint64_t>();
        s.skip(8 + 1 + 2 + 1 + 4); // requirements, model, cycles, registers, hash
        skip_states(s);
        for (int k = 0; k < samplers; k++) skip_states(s);
        s.skip(samplers + constants[0]);
        for (size_t k = 0; k < constants[1]; k++) out.shaders[i].vertex.push_back(s.get<uint8_t>());
        for (size_t k = 0; k < constants[2]; k++) out.shaders[i].pixel.push_back(s.get<uint8_t>());
        s.skip(constants[3] + constants[4]);
        for (int k = 0; k < remaps; k++) out.shaders[i].samplers.push_back(s.get<uint8_t>());
    }

    const Bytes mtl = read_file(folder / "renderable/level_models.mtl");
    Reader m{mtl, 8};
    const size_t records = size_t(m.get<uint32_t>()) + 4;
    m.at = 16;
    const size_t vertex_constants = m.get<uint32_t>();
    const size_t pixel_constants = m.get<uint32_t>();
    const Bytes cst = read_file(folder / "renderable/level_models.cst");
    m.at = 40;
    out.materials.resize(m.get<uint16_t>());
    if (m.get<uint16_t>() != 296) throw std::runtime_error("level_models.mtl: records are not 296 bytes");
    for (Material& x : out.materials) x.name = m.text();
    for (size_t i = 0; i < out.materials.size(); i++) {
        m.at = records + i * 296;
        for (int k = 0; k < 12; k++) {
            const TextureRef ref{m.get<int16_t>(), m.get<int16_t>()};
            if (ref.source != -1) out.materials[i].textures.push_back(ref);
        }
        m.skip(8);
        uint32_t first[5];
        uint8_t count[5];
        for (uint32_t& x : first) x = m.get<uint32_t>();
        out.materials[i].at = {first[0] * 4, uint32_t(vertex_constants) + first[1] * 4, uint32_t(pixel_constants) + first[2] * 4};
        for (uint8_t& x : count) x = m.get<uint8_t>();
        Reader c{cst, vertex_constants + size_t(first[1]) * 4};
        for (int k = 0; k < count[1]; k++) out.materials[i].vertex.push_back(c.get<float>());
        c.at = pixel_constants + size_t(first[2]) * 4;
        for (int k = 0; k < count[2]; k++) out.materials[i].pixel.push_back(c.get<float>());
        m.skip(11);
        out.materials[i].shader = m.get<int32_t>();
    }
    return out;
}

const TextureRef* Materials::texture(size_t material, size_t slot) const {
    if (material >= materials.size()) return nullptr;
    const Material& m = materials[material];
    if (m.shader < 0 || size_t(m.shader) >= shaders.size()) return nullptr;
    const Shader& s = shaders[size_t(m.shader)];
    if (slot >= s.samplers.size() || s.samplers[slot] >= m.textures.size()) return nullptr;
    return &m.textures[s.samplers[slot]];
}

static const float* number(const std::vector<uint8_t>& places, const std::vector<float>& constants, size_t index, size_t count) {
    return index >= places.size() || places[index] == 255 || places[index] + count > constants.size() ? nullptr : &constants[places[index]];
}

const float* Materials::parameter(size_t material, size_t index, size_t count) const {
    if (material >= materials.size() || materials[material].shader < 0 || size_t(materials[material].shader) >= shaders.size()) return nullptr;
    return number(shaders[size_t(materials[material].shader)].pixel, materials[material].pixel, index, count);
}

const float* Materials::vertex_parameter(size_t material, size_t index, size_t count) const {
    if (material >= materials.size() || materials[material].shader < 0 || size_t(materials[material].shader) >= shaders.size()) return nullptr;
    return number(shaders[size_t(materials[material].shader)].vertex, materials[material].vertex, index, count);
}

Pixels decode_top(const TexturePack& pack, const Texture& t) {
    const Image& i = t.best();
    const int u = unit(t.format);
    Pixels out;
    const bool blocks = t.format == TextureFormat::Bc1 || t.format == TextureFormat::Bc2 || t.format == TextureFormat::Bc3 ||
                        t.format == TextureFormat::Bc5 || t.format == TextureFormat::Bc7;
    if (!i.length || (!blocks && u != -4 && u != -1)) return out;
    const size_t w = i.width, h = i.height;
    Bytes data(u > 0 ? ((w + 3) / 4) * ((h + 3) / 4) * size_t(u) : w * h * size_t(-u));
    if (data.size() > i.length) throw std::runtime_error(t.name + ": shorter than its size");
    std::ifstream file(pack.pak, std::ios::binary);
    file.seekg(std::streamoff(i.offset));
    if (!file.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()))) throw std::runtime_error("cannot read " + pack.pak.string());
    out.width = uint32_t(w); out.height = uint32_t(h);
    out.rgba.resize(w * h * 4);
    if (!blocks) {
        for (size_t k = 0; k < w * h; k++) {
            const uint8_t* s = &data[k * size_t(-u)];
            uint8_t* d = &out.rgba[k * 4];
            if (u == -4) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = t.format == TextureFormat::Bgrx8 ? 255 : s[3]; }
            else if (t.format == TextureFormat::A8) { d[0] = d[1] = d[2] = 255; d[3] = s[0]; }
            else { d[0] = d[1] = d[2] = s[0]; d[3] = 255; }
        }
        return out;
    }
    for (size_t y = 0; y < h; y += 4)
        for (size_t x = 0; x < w; x += 4) {
            const uint8_t* s = &data[((y / 4) * ((w + 3) / 4) + x / 4) * size_t(u)];
            uint8_t px[64] = {};
            if (t.format == TextureFormat::Bc1) bcdec_bc1(s, px, 16);
            else if (t.format == TextureFormat::Bc2) bcdec_bc2(s, px, 16);
            else if (t.format == TextureFormat::Bc3) bcdec_bc3(s, px, 16);
            else if (t.format == TextureFormat::Bc7) bcdec_bc7(s, px, 16);
            else {
                uint8_t rg[32];
                bcdec_bc5(s, rg, 8);
                for (int k = 0; k < 16; k++) { px[k * 4] = rg[k * 2]; px[k * 4 + 1] = rg[k * 2 + 1]; px[k * 4 + 3] = 255; }
            }
            for (size_t j = 0; j < std::min<size_t>(4, h - y); j++)
                std::memcpy(&out.rgba[((y + j) * w + x) * 4], px + j * 16, std::min<size_t>(4, w - x) * 4);
        }
    return out;
}

} // namespace iso
