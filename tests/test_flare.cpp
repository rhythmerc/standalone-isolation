// What a flare's fire is drawn with in a level (src/formats/flare.h), from a small made-up script; and the fire itself (src/render/flare_fire.h).
#include "test_framework.h"

#include "formats/flare.h"
#include "render/flare_fire.h"

#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace iso;
using S = FlareSurfaces;

namespace {

struct Script {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(32);
    std::vector<uint32_t> at; // of its scripts, / 4
    void word(size_t to, uint32_t v) { if (bytes.size() < to + 4) bytes.resize(to + 4); std::memcpy(&bytes[to], &v, 4); }
    void add(const std::string& name, const std::vector<int>& shows, bool more = false) {
        const size_t text = bytes.size();
        bytes.resize(text + 4), bytes.insert(bytes.end(), name.begin(), name.end()), bytes.push_back(0), bytes.resize((bytes.size() + 3) / 4 * 4);
        const size_t list = bytes.size();
        for (const int first : shows) { const size_t e = bytes.size(); bytes.resize(e + 40), word(e + 28, 0x45d153dc), word(e + 32, uint32_t(first)), word(e + 36, 1); }
        if (more) { const size_t e = bytes.size(); bytes.resize(e + 40), word(e + 28, 0x1234), word(e + 32, 9999); } // (of another kind: no surface)
        const size_t is = bytes.size();
        bytes.resize(is + 4 + 16 + 12 * 8);
        word(is + 4, 0x7f000000u | uint32_t(text / 4)), word(is + 4 + 16 + 7 * 8, uint32_t(list / 4)), word(is + 4 + 16 + 7 * 8 + 4, uint32_t(shows.size() + more));
        at.push_back(uint32_t(is / 4));
    }
    std::filesystem::path write(const char* name) {
        const size_t list = bytes.size();
        for (const uint32_t a : at) word(bytes.size(), a);
        word(20, uint32_t(list / 4)), word(24, uint32_t(at.size()));
        const auto folder = std::filesystem::temp_directory_path() / (std::string(name) + std::to_string(getpid()));
        std::filesystem::create_directories(folder / "world");
        std::ofstream(folder / "world/commands.pak", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        return folder;
    }
};
std::vector<int> from(int first, int count) { std::vector<int> v; for (int i = 0; i < count; i++) v.push_back(first + i); return v; }
constexpr float kUpright[12] = {1, 0, 0, 5, 0, 1, 0, 2, 0, 0, 1, -3};

FlareFire at_age(float age, const float (&rows)[12], bool smoke = false) {
    FlareFire f;
    for (float t = 0; t < age; t += 1 / 72.0f) f.step(t, rows, smoke);
    f.step(age, rows, smoke);
    return f;
}
size_t of(const FlareFire& f, S::Part part) { for (int j = 0; j < f.kJets; j++) if (f.jets()[size_t(j)].part == part) return f.puffs(j).size(); return 0; }

} // namespace

TEST(flare_surfaces_from_the_scripts) {
    Script s;
    s.add("ARCHETYPES\\DOORS\\SOMETHING", from(7, 16));
    s.add("REQUIRED_ASSETS\\FLARE_VFX\\FX_EMERGENCY_FLARE_HELD", from(100, 16), true);
    s.add("Required_Assets\\Flare_VFX\\Flare_Spark_VFX", from(200, 5)); // (as in a level that CathodeLib has saved)
    s.add("REQUIRED_ASSETS\\FLARE_VFX\\FX_EMERGENCY_FLARE", from(300, 3));
    s.add("REQUIRED_ASSETS\\WEAPONS\\FLARE\\BASE", {1, 2, 400});
    s.add("REQUIRED_ASSETS\\FLARE_VFX\\FLARE_STRIKE", from(500, 3)); // (one too few: not the list that is known)
    const auto folder = s.write("iso_flare_");
    const FlareSurfaces f = find_flare(folder);
    CHECK(f.any() && f.of[S::Glow] == 100 && f.of[S::Flame] == 111 && f.of[S::Bursts] == 112 && f.of[S::Strikes] == 200 && f.of[S::Spray] == 204 && f.of[S::Great] == 400);
    CHECK(f.of[S::Flash] == -1 && f.of[S::Struck] == -1);
    CHECK(f.game.contains(301) && f.game.contains(111) && f.game.contains(501) && !f.game.contains(8) && !f.game.contains(9999));
    std::filesystem::remove_all(folder);
    CHECK(!find_flare(folder).any());
}

TEST(flare_fire_is_struck_then_burns_then_is_out) {
    const FlareFire early = at_age(1, kUpright), burning = at_age(20, kUpright);
    CHECK(of(early, S::Spray) > 10 && of(early, S::Flame) == 0);
    CHECK(of(burning, S::Spray) == 0 && of(burning, S::Struck) == 0);
    CHECK(of(burning, S::Flame) > 15 && of(burning, S::Flame) < 35); // 48 a second, for half of one
    CHECK(of(burning, S::Smoke) == 0 && of(at_age(20, kUpright, true), S::Smoke) > 70);
    CHECK(FlareFire::great(1) > 0.05f && FlareFire::great(1) < 0.3f && FlareFire::great(20) > 1.5f && FlareFire::great(20) < 4);
    CHECK(FlareFire::glow(1) == 0 && FlareFire::glow(20) > 0.9f && FlareFire::struck(20) == 0);
    CHECK(FlareFire::great(119) < 0.7f * 2.65f && FlareFire::great(120.5f) == 0 && FlareFire::glow(120.5f) == 0);
    FlareFire last = at_age(118, kUpright);
    for (float t = 118; t < 121.5f; t += 1 / 72.0f) last.step(t, kUpright, false);
    for (int j = 0; j < last.kJets; j++) CHECK(last.puffs(j).empty());
}

TEST(flare_sparks_are_the_worlds) {
    FlareFire f = at_age(5, kUpright);
    const auto sparks = [&] { return f.puffs(2); };
    CHECK(!sparks().empty());
    for (const LivePuff& p : sparks()) CHECK(std::hypot(p.at[0] - 5, p.at[2] + 3) < 1.5f && p.at[1] > -0.5f && p.at[1] < 4);
    // The flare put elsewhere: those that are in the air stay where they are.
    const LivePuff was = sparks().back();
    float other[12];
    std::copy_n(kUpright, 12, other), other[3] = 50;
    f.step(5 + 1 / 72.0f, other, false);
    bool there = false;
    for (const LivePuff& p : sparks()) there |= p.number == was.number && std::abs(p.at[0] - was.at[0]) < 0.1f;
    CHECK(there);
    // One that is met as it burns already has none of the shower it was struck with; nor does a wait bring all at once what did not come off in it.
    FlareFire late;
    late.step(40, kUpright, false), late.step(60, kUpright, false);
    CHECK(of(late, S::Struck) == 0 && of(late, S::Sparks) < 6 && of(late, S::Flame) < 11);
}
