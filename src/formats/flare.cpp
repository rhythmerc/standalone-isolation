#include "formats/flare.h"

#include "formats/level.h"

#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace iso {

// commands.pak: at 12, where its parameters are and how many, where its scripts are (both / 4) and how many. A script: its name (/ 4, 24 bits), what it was told, its number, and twelve
// lists, each where (/ 4) and how many; the eighth is of what it shows: 40 bytes each, place and turn, its name, its kind, the first surface and how many.
FlareSurfaces find_flare(const std::filesystem::path& folder) {
    FlareSurfaces out;
    out.of.fill(-1);
    const auto path = folder / "world/commands.pak";
    if (!std::filesystem::exists(path)) return out;
    const Bytes b = read_file(path);
    const auto word = [&](size_t at) { uint32_t w = 0; if (at + 4 <= b.size()) std::memcpy(&w, &b[at], 4); return w; };
    const auto text = [&](size_t at) { size_t n = 0; while (at + n < b.size() && b[at + n]) n++; return at < b.size() ? std::string_view(reinterpret_cast<const char*>(&b[at]), n) : std::string_view{}; };
    constexpr uint32_t kShown = 0x45d153dc; // RENDERABLE_INSTANCE
    using S = FlareSurfaces;
    struct Kind { std::string_view name; size_t count; std::vector<std::pair<int, size_t>> parts; }; // of so many, which is what
    static const Kind kinds[] = {
        {"FLARE_VFX\\FX_EMERGENCY_FLARE_HELD", 16, {{S::Glow, 0}, {S::Core, 1}, {S::Bright, 3}, {S::Smoke, 8}, {S::Sparks, 9}, {S::Hot, 10}, {S::Flame, 11}, {S::Bursts, 12}, {S::Tail, 14}}},
        {"FLARE_VFX\\FLARE_SPARK_VFX", 5, {{S::Strikes, 0}, {S::StrikesCore, 1}, {S::StrikesBright, 2}, {S::Spray, 4}}},
        {"FLARE_VFX\\FLARE_STRIKE", 4, {{S::Flash, 2}, {S::Struck, 3}}},
        {"WEAPONS\\FLARE\\BASE", 3, {{S::Great, 2}}},
        {"EQUIPMENT\\FLARE_HELD", 0, {}}, {"FLARE_VFX\\FX_EMERGENCY_FLARE", 0, {}}, {"FLARE_VFX\\FLAREWALLINTERACTION", 0, {}}, {"THROWN\\FLARE", 0, {}}};
    const size_t scripts = size_t(word(20)) * 4, count = word(24);
    for (size_t i = 0; i < count && scripts + i * 4 + 4 <= b.size(); i++) {
        const size_t at = size_t(word(scripts + i * 4)) * 4 + 4;
        std::string name(text(size_t(word(at) & 0xffffff) * 4 + 4)); // (in capitals in the game's levels, not in one that CathodeLib has saved: the dev room)
        for (char& c : name) if (c >= 'a' && c <= 'z') c = char(c - 32);
        if (name.find("FLARE") == name.npos) continue;
        const size_t list = at + 16 + 7 * 8, from = size_t(word(list)) * 4, many = word(list + 4);
        std::vector<int> shown;
        for (size_t k = 0; k < many && from + k * 40 + 40 <= b.size(); k++) if (word(from + k * 40 + 28) == kShown) shown.push_back(int(word(from + k * 40 + 32)));
        for (const Kind& kind : kinds) {
            if (!name.ends_with(kind.name)) continue;
            out.game.insert(shown.begin(), shown.end());
            if (kind.count && shown.size() == kind.count) for (const auto& [part, k] : kind.parts) out.of[size_t(part)] = shown[k];
        }
    }
    return out;
}

} // namespace iso
