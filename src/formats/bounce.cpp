#include "formats/bounce.h"

#include "formats/reader.h"

#include <cmath>
#include <fstream>
#include <map>
#include <unordered_map>

namespace iso {
namespace {

float half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : std::ldexp(float(m + 1024), e - 25);
    return h & 0x8000 ? -v : v;
}

BounceSlice load_slice(const Bytes& file, size_t start, const std::unordered_map<uint32_t, int>& placements) {
    constexpr size_t kSize = BounceSlice::kSize, kSources = BounceSlice::kSources;
    Reader head{file, start};
    if (head.get<uint32_t>() != 0x73647272 || head.get<uint32_t>() != 10003) throw std::runtime_error("radiosity_runtime.bin: a slice is not rrds 10003");
    std::array<uint32_t, 22> lists{};
    for (uint32_t& at : lists) at = head.get<uint32_t>();
    // A list: how many 4 bytes or entries, then those.
    auto list = [&](size_t which, uint32_t count) {
        Reader in{file, lists[which]};
        if (in.get<uint32_t>() != count) throw std::runtime_error("radiosity_runtime.bin: a list is not as long as expected");
        return in;
    };
    BounceSlice s;
    Reader sources = list(0, kSize * kSources / 2), weights = list(1, kSize * kSources / 4), receivers = list(2, kSize), places = list(3, kSize), normals = list(4, kSize);
    Reader colors = list(5, kSize), clusters = list(6, kSize), texels = list(14, kSize);
    s.sources.resize(kSize * kSources), s.weights.resize(kSize * kSources);
    for (uint16_t& c : s.sources) if ((c = sources.get<uint16_t>()) >= kSize) c = 0; // (x, y of 256 x 64)
    float decoded[256];
    for (int i = 0; i < 256; i++) decoded[i] = i ? std::exp2(float(i) / 255 * 22.6096f) * 1.48436e-7f - 1.48437e-7f : 0;
    for (float& w : s.weights) w = decoded[weights.get<uint8_t>()];
    s.receivers.resize(kSize);
    std::vector<bool> there(kSize);
    for (size_t i = 0; i < kSize; i++) {
        s.receivers[i] = receivers.get<std::array<float, 3>>();
        there[i] = receivers.get<float>() > 0;
    }
    s.patches.resize(kSize), s.clusters.resize(kSize), s.receiver_of.resize(kSize);
    for (size_t i = 0; i < kSize; i++) {
        BounceSlice::Patch& p = s.patches[i];
        for (float& v : p.at) v = half(places.get<uint16_t>());
        p.size = half(places.get<uint16_t>());
        const auto n = normals.get<std::array<uint8_t, 4>>(), c = colors.get<std::array<uint8_t, 4>>();
        float length = 0;
        for (size_t k = 0; k < 3; k++) /* z, y, x and blue, green, red */ p.normal[k] = (float(n[2 - k]) - 127) / 128, p.color[k] = float(c[2 - k]) / 255, length += p.normal[k] * p.normal[k];
        for (float& v : p.normal) v /= std::max(std::sqrt(length), 1e-6f);
        for (float& v : s.clusters[i].at) v = half(clusters.get<uint16_t>());
        s.clusters[i].count = uint32_t(half(clusters.get<uint16_t>()));
        const auto receiver = texels.get<uint16_t>();
        const auto x = texels.get<uint8_t>(), y = texels.get<uint8_t>();
        s.receiver_of[i] = receiver < kSize && there[receiver] ? receiver : BounceSlice::kNone;
        if (p.size > 0 && x < BounceSlice::kSide && y < BounceSlice::kSide) p.texel = uint16_t(x + BounceSlice::kSide * y);
    }
    // The pairs of a cluster and a patch, sorted here by cluster.
    uint32_t total = 0;
    for (auto& c : s.clusters) c.first = total, total += c.count;
    s.members.resize(total);
    Reader pairs = list(7, total);
    std::vector<uint32_t> filled(kSize);
    for (uint32_t i = 0; i < total; i++) {
        const auto cluster = pairs.get<uint16_t>(), patch = pairs.get<uint16_t>();
        if (cluster >= kSize || patch >= kSize || filled[cluster] >= s.clusters[cluster].count) throw std::runtime_error("radiosity_runtime.bin: a cluster has more patches than it says");
        s.members[s.clusters[cluster].first + filled[cluster]++] = patch;
    }
    // The receivers in the open: after the box they are in and how many cells it has, 8 bytes each: the texel's x and y (0xFFFF: none),
    // then six bytes, not known. (How many there are is not said; other numbers follow, which are no texels of such receivers.)
    const size_t from = size_t(lists[10]) + 40;
    size_t end = file.size();
    for (const uint32_t at : lists) if (at > lists[10]) end = std::min(end, size_t(at));
    for (size_t at = from; at + 8 <= end; at += 8) {
        const uint8_t* const b = file.data() + at;
        if (b[0] == 0xFF && b[1] == 0xFF) {
            if (b[2] | b[3] | b[4] | b[5] | b[6] | b[7]) break;
            continue;
        }
        if (b[0] >= BounceSlice::kSide || b[1] >= BounceSlice::kSide) break;
        const uint16_t texel = uint16_t(b[0] + BounceSlice::kSide * b[1]);
        if (s.receiver_of[texel] == BounceSlice::kNone) break;
        s.probes.push_back(texel);
    }
    // What glows: by placement's number a stretch of the records of patches.
    Reader glowing{file, lists[18]}, records{file, lists[11]};
    const uint32_t objects = glowing.get<uint32_t>(), all = records.get<uint32_t>();
    for (uint32_t i = 0; i < objects; i++) {
        const uint32_t first = glowing.get<uint32_t>(), number = glowing.get<uint32_t>(), count = glowing.get<uint32_t>() & 0xFFFF;
        const auto of = placements.find(number);
        if (of == placements.end()) continue;
        if (first > all || count > all - first) throw std::runtime_error("radiosity_runtime.bin: what glows is not in its list");
        Reader r{file, lists[11] + 4 + size_t(first) * 16};
        for (uint32_t k = 0; k < count; k++) {
            const uint32_t patch = r.get<uint32_t>() & 0xFFFF;
            const auto c = r.get<std::array<uint8_t, 4>>(); // the root of its material's tint; its strength in sixteenths
            const float share = float(std::min(r.get<uint32_t>(), 255u)) / 255;
            r.skip(4); // (white: a tint)
            if (patch >= kSize) throw std::runtime_error("radiosity_runtime.bin: what glows is on no patch");
            auto square = [&](size_t k2) { return float(c[k2]) * float(c[k2]) / 65025; };
            s.glows.push_back({uint16_t(patch), of->second, 4 * share * share, float(c[3]) / 16, {square(0), square(1), square(2)}});
        }
    }
    return s;
}

} // namespace

Bounce load_bounce(const std::filesystem::path& folder, const Level& level) {
    Bounce out;
    out.of.resize(level.placements.size());
    const auto path = folder / "renderable/radiosity_runtime.bin";
    if (!std::filesystem::exists(path) || std::filesystem::file_size(path) == 0) return out; // (two levels have it empty)
    const Bytes file = read_file(path);
    Reader in{file};
    if (in.get<uint32_t>() != 0x74647272 || in.get<uint32_t>() != 44) throw std::runtime_error("radiosity_runtime.bin: not rrdt 44");
    in.skip(size_t(in.get<uint32_t>()) * 64); // (not known: noise in what was looked at)
    auto numbers = [&] {
        const uint32_t count = in.get<uint32_t>();
        if (count > file.size() / 4) throw std::runtime_error("radiosity_runtime.bin: too short");
        std::vector<uint32_t> v(count);
        for (uint32_t& x : v) x = in.get<uint32_t>();
        return v;
    };
    const std::vector<uint32_t> slices = numbers(), slice_of = numbers();
    std::unordered_map<uint32_t, int> placements; // by their own numbers
    for (size_t i = 0; i < level.placements.size(); i++) placements.emplace(level.placements[i].number, int(i));
    for (const uint32_t at : slices) out.slices.push_back(load_slice(file, at, placements));

    std::map<uint32_t, uint32_t> instances; // by the placement's own number
    std::ifstream map(folder / "renderable/radiosity_instance_map.txt");
    for (uint32_t instance, number; map >> instance >> number;) instances.emplace(number, instance);
    for (size_t i = 0; i < level.placements.size(); i++) {
        const auto it = instances.find(level.placements[i].number);
        if (it == instances.end() || it->second >= slice_of.size() || slice_of[it->second] >= out.slices.size()) continue;
        float t[4];
        std::memcpy(t, level.placements[i].constants.data() + 96, sizeof t);
        out.of[i] = {int(slice_of[it->second]), {t[0], t[1]}, {t[2], t[3]}};
    }
    return out;
}

} // namespace iso
