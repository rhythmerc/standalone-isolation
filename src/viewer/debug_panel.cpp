#include "viewer/debug_panel.h"
#include "viewer/levels.h"

#include <imgui.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <tuple>
#include <cfloat>

namespace iso {

std::vector<std::string> Display::options() const {
    std::vector<std::string> all = {"--msaa", std::to_string(msaa), taa ? "--taa" : "--no-taa", upscale ? "--upscale" : "--no-upscale", "--taa-fall", std::to_string(fall), "--taa-blend", std::to_string(blend), "--eye-scale", std::to_string(scale), dynamic ? "--dynamic" : "--no-dynamic", "--dynamic-least", std::to_string(least),
            "--sharpen", sharpening == Sharpening::Rcas ? "rcas" : sharpening == Sharpening::Qsr ? "qsr" : "off", "--rcas", std::to_string(rcas), qsr_quality ? "--qsr-quality" : "--qsr-fast",
            space_warp ? "--space-warp" : "--no-space-warp", "--foveation", std::to_string(foveation), "--grade", graded ? "game" : "plain", "--reflections", reflections == 0 ? "off" : reflections == 1 ? "game" : "room",
            "--smoke-depths", std::to_string(depths), "--sparks", std::to_string(sparks), "--forms", std::to_string(forms), "--dynamic-room", std::to_string(room), "--particles", std::to_string(quality.particles), "--anisotropy", std::to_string(quality.anisotropy), "--cell-lamps", std::to_string(quality.lamps), "--lamp-map", std::to_string(quality.lamp_map), "--samples", std::to_string(quality.samples), "--smoke-cover", std::to_string(quality.smoke), "--least-smoke", std::to_string(quality.least_smoke), "--puffs", std::to_string(quality.puffs), "--lamp-turns", quality.lamp_turns ? "1" : "0", "--coarse-edges", quality.coarse_edges ? "1" : "0", "--smallest", std::to_string(quality.smallest), "--movement", quality.movement ? "whole" : "half", "--glow", std::to_string(quality.glow), "--flare-parts", std::to_string(effects.flare), "--bounce", bounce ? "1" : "0", "--turn", comfort.snap ? "snap" : "smooth", "--turn-step", std::to_string(comfort.step), "--turn-speed", std::to_string(comfort.turn_speed), comfort.body ? "--body" : "--no-body", comfort.hands ? "--hands" : "--no-hands", comfort.blink ? "--blink" : "--no-blink", comfort.cards ? "--cards" : "--no-cards", comfort.things ? "--things" : "--no-things", comfort.flares ? "--flares" : "--no-flares", "--hand-lean", std::to_string(comfort.hand_lean), "--hand-size", std::to_string(comfort.hand_size),
            "--sound", sound.spatial ? "spatial" : "stereo", "--sound-ears", std::to_string(sound.ears), "--sound-walls", std::to_string(sound.walls), "--sound-singly", std::to_string(sound.singly), "--refresh", std::to_string(refresh), torch ? "--torch" : "--no-torch", "--walk-straight", std::to_string(comfort.straight), "--walk-by", comfort.walk_by == 0 ? "head" : comfort.walk_by == 1 ? "off" : "primary", "--shadows", shadows.lamps ? "1" : "0", "--torch-shadows", shadows.torch ? "1" : "0", "--torch-map", std::to_string(shadows.torch_side), "--shadow-filter", shadows.filter ? "soft" : "sharp"};
    const std::pair<const char*, bool> on[] = {{"--no-particles", effects.particles}, {"--no-smoke-shadows", effects.smoke_shadows}, {"--no-steady-smoke", effects.steady_smoke}, {"--round-smoke", !effects.round_smoke}, {"--flare-smoke", !effects.flare_smoke}, {"--no-fog", effects.fog}, {"--no-shafts", effects.shafts}, {"--no-mixed", mixed}, {"--no-lenses", lenses}, {"--no-smoke-stays", effects.smoke_stays}, {"--no-clothes", effects.clothes}, {"--no-probes", effects.probes}, {"--no-ladders", comfort.ladders}, {"--ladder-shift", !comfort.ladder_shift}, {"--no-wheel", comfort.wheel}, {"--no-wheel-ray", comfort.wheel_ray}, {"--wheel-to-eyes", comfort.wheel_to_hand}, {"--no-calls", comfort.calls}, {"--knows-flares", !comfort.knows_flares}, {"--knows-stash", !comfort.knows_stash}};
    for (const auto& [without, is] : on) if (!is) all.push_back(without);
    return all;
}

DebugPanel::DebugPanel(SDL_Renderer* renderer) : renderer_(renderer) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(1.8f);
    style.WindowRounding = 10, style.FrameRounding = 6, style.GrabMinSize = 30;
    ImFontConfig font;
    font.SizePixels = 28;
    io.Fonts->AddFontDefaultVector(&font);
    style.FontSizeBase = 28;
    ImGui_ImplSDLRenderer3_Init(renderer_);
}

DebugPanel::~DebugPanel() {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui::DestroyContext();
}

bool DebugPanel::draw(Display& d, const Facts& facts, const Pointer& pointer, int w, int h, float dt) {
    const Display before = d;
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(w), float(h));
    io.DeltaTime = std::clamp(dt, 1e-4f, 0.1f);
    if (pointer.on) io.AddMousePosEvent(pointer.u * float(w), pointer.v * float(h));
    else io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    io.AddMouseButtonEvent(0, pointer.on && pointer.pressed);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::SetNextWindowBgAlpha(0.94f);
    ImGui::Begin("Display", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
    ImGui::TextUnformatted(facts.times.empty() ? "measuring..." : facts.times.c_str());
    ImGui::Separator();
    const float at = 260, wide = 560;
    auto row = [&](const char* name) { ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(name); ImGui::SameLine(at); };
    auto choice = [&](const char* name, bool on, bool can = true) {
        ImGui::BeginDisabled(!can);
        const bool taken = ImGui::RadioButton(name, on);
        ImGui::EndDisabled();
        ImGui::SameLine(0, 36);
        return taken;
    };
    ImGui::PushItemWidth(wide);

    for (int n = 0; n < 5; n++) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(n == tab_ ? ImGuiCol_ButtonActive : ImGuiCol_FrameBg));
        if (ImGui::Button(n == 0 ? "Picture" : n == 1 ? "Light" : n == 2 ? "Moving" : n == 3 ? "Effects" : "Levels", {232, 0})) tab_ = n, scale_ = 0;
        ImGui::PopStyleColor();
        ImGui::SameLine();
    }
    ImGui::NewLine();
    ImGui::Spacing();

    if (tab_ == 0) {
        row("MSAA");
        ImGui::PushID("msaa");
        for (int n : {1, 2, 4}) if (choice(n == 1 ? "Off" : n == 2 ? "2x" : "4x", d.msaa == n, std::find(facts.msaa.begin(), facts.msaa.end(), n) != facts.msaa.end())) d.msaa = n;
        ImGui::PopID();
        ImGui::NewLine();

        row("TAA");
        ImGui::Checkbox("##taa", &d.taa);
        ImGui::BeginDisabled(!d.taa);
        ImGui::SameLine(0, 36), ImGui::Checkbox("Upscale", &d.upscale);
        row("  Sharpness");
        ImGui::SliderFloat("##fall", &d.fall, 0.5f, 20, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        row("  New frame");
        float share = d.blend * 100;
        if (ImGui::SliderFloat("##blend", &share, 3, 30, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) d.blend = share / 100;
        ImGui::SameLine(), ImGui::TextDisabled("less: steadier");
        ImGui::EndDisabled();

        // (Set when it is let go: the frame's pictures are made again.)
        row("Resolution");
        float percent = (scale_ > 0 ? scale_ : d.scale) * 100;
        if (ImGui::SliderFloat("##scale", &percent, 50, 150, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) scale_ = std::clamp(float(int(percent / 5 + 0.5f)) * 0.05f, 0.5f, 1.5f);
        if (scale_ > 0 && !ImGui::IsItemActive()) d.scale = scale_, scale_ = 0;
        const float scale = scale_ > 0 ? scale_ : d.scale;
        ImGui::SameLine(), ImGui::TextDisabled("%.0f x %.0f", double(float(facts.width) * scale), double(float(facts.height) * scale));

        row("  Dynamic");
        ImGui::Checkbox("##dynamic", &d.dynamic);
        ImGui::SameLine(), ImGui::SetNextItemWidth(wide - 60);
        ImGui::BeginDisabled(!d.dynamic);
        float least = d.least * 100;
        if (ImGui::SliderFloat("##least", &least, 50, 130, "at least %.0f%%", ImGuiSliderFlags_AlwaysClamp)) d.least = float(int(least / 5 + 0.5f)) * 0.05f;
        ImGui::EndDisabled();
        ImGui::SameLine(), ImGui::Text("now %.0f%%", double(facts.now * 100));

        row("Sharpening");
        ImGui::PushID("sharpening");
        if (choice("Off", d.sharpening == Sharpening::Off)) d.sharpening = Sharpening::Off;
        if (choice("RCAS", d.sharpening == Sharpening::Rcas)) d.sharpening = Sharpening::Rcas;
        if (choice("QSR", d.sharpening == Sharpening::Qsr, facts.qsr)) d.sharpening = Sharpening::Qsr;
        ImGui::PopID();
        ImGui::NewLine();
        row("  Strength");
        if (d.sharpening == Sharpening::Qsr) {
            if (choice("Fast", !d.qsr_quality)) d.qsr_quality = false;
            if (choice("Quality", d.qsr_quality)) d.qsr_quality = true;
            ImGui::NewLine();
        } else {
            ImGui::BeginDisabled(d.sharpening == Sharpening::Off);
            float strength = d.rcas * 100;
            if (ImGui::SliderFloat("##rcas", &strength, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) d.rcas = strength / 100;
            ImGui::EndDisabled();
        }

        row("Space warp");
        ImGui::Checkbox("##warp", &d.space_warp);
        row("Refresh rate");
        ImGui::PushID("refresh");
        for (int n : facts.rates) if (choice(std::to_string(n).c_str(), d.refresh == n)) d.refresh = n;
        ImGui::PopID();
        ImGui::TextDisabled("%d drawn", d.space_warp || facts.half_rate ? d.refresh / 2 : d.refresh);
        row("Foveation");
        ImGui::PushID("foveation");
        for (int n = 0; n < 4; n++) if (choice(n == 0 ? "Off" : n == 1 ? "Low" : n == 2 ? "Medium" : "High", d.foveation == n)) d.foveation = n;
        ImGui::PopID();
        ImGui::NewLine();
    } else if (tab_ == 1) {
        row("Colours");
        ImGui::PushID("colours");
        if (choice("The game's", d.graded)) d.graded = true;
        if (choice("Plain", !d.graded)) d.graded = false;
        ImGui::PopID();
        ImGui::NewLine();
        row("Reflections");
        ImGui::PushID("reflections");
        for (int n = 0; n < 3; n++) if (choice(n == 0 ? "Off" : n == 1 ? "Game's" : "In the room", d.reflections == n)) d.reflections = n;
        ImGui::PopID();
        ImGui::NewLine();
        row("Bounce light");
        ImGui::Checkbox("##bounce", &d.bounce);
        row("Water");
        float of = d.quality.particles * 100;
        if (ImGui::SliderFloat("##particles", &of, 25, 100, "%.0f%% of the size shown", ImGuiSliderFlags_AlwaysClamp)) d.quality.particles = float(int(of / 5 + 0.5f)) * 0.05f;
        row("Shadows");
        ImGui::Checkbox("##shadows", &d.shadows.lamps);
        row("Torch");
        ImGui::Checkbox("##lit", &d.torch);
        row("  Shadows");
        ImGui::Checkbox("##torch", &d.shadows.torch);
        row("  Map");
        ImGui::PushID("map");
        for (int n : {512, 1024, 2048}) if (choice(std::to_string(n).c_str(), d.shadows.torch_side == n, d.shadows.torch)) d.shadows.torch_side = n;
        ImGui::PopID();
        ImGui::NewLine();
        row("Shadow edges");
        ImGui::PushID("edges");
        if (choice("Sharp", d.shadows.filter == 0)) d.shadows.filter = 0;
        if (choice("Soft", d.shadows.filter != 0)) d.shadows.filter = 1;
        ImGui::PopID();
        ImGui::NewLine();
        row("Quality");
        ImGui::PushID("quality");
        for (const Quality* q : {&kQuest, &kPc}) if (choice(q == &kPc ? "PC's" : "Headset's", d.quality == *q)) d.quality = *q;
        ImGui::PopID();
        ImGui::TextDisabled("(water, maps, small things)");
    } else if (tab_ == 3) {
        bool thinner = d.quality.puffs < 1 || d.quality.least_smoke < 1;
        const bool thin = thinner;
        const std::tuple<const char*, const char*, bool*> all[] = {{"Water, smoke", "", &d.effects.particles}, {"  In shadow", "the lamps' shadows fall in them", &d.effects.smoke_shadows}, {"Fog", "", &d.effects.fog}, {"Light shafts", "", &d.effects.shafts},
            {"  Mixed as light", "what glows shows through all three", &d.mixed}, {"Clothes", "their dirt, wear, folds and fuzz", &d.effects.clothes}, {"Things lit", "and people, by the walls about them", &d.effects.probes},
            {"Coarse edges", "enlarged less finely away from the middle (no saving so far)", &d.quality.coarse_edges}, {"Shadow turns", "a saving: moving shadows every other frame", &d.quality.lamp_turns}, {"Thinner smoke", "a saving, where much of it is in view", &thinner},
            {"Round smoke", "", &d.effects.round_smoke}, {"Flare smoke", "", &d.effects.flare_smoke}};
        for (const auto& [name, what, on] : all) {
            row(name);
            ImGui::PushID(name), ImGui::Checkbox("##on", on), ImGui::PopID();
            ImGui::SameLine(0, 36), ImGui::TextDisabled("%s", what);
            // (No room for more rows: these two beside the ones they belong to.)
            if (on == &d.effects.particles) {
                bool small = d.depths > 1;
                ImGui::SameLine(0, 0);
                if (ImGui::Checkbox("Small depths", &small)) d.depths = small ? 2 : 1;
                ImGui::SameLine(0, 36), ImGui::TextDisabled("the same picture; no saving so far");
            }
            if (on == &d.effects.fog) {
                bool shorter = d.quality.glow < 1;
                ImGui::SameLine(0, 0);
                if (ImGui::Checkbox("Glow cut short", &shorter)) d.quality.glow = shorter ? kQuest.glow : 1;
                ImGui::SameLine(0, 36), ImGui::TextDisabled("a saving: a flare's in the hand, where it is faintest");
            }
            if (on == &d.effects.shafts) ImGui::SameLine(0, 0), ImGui::Checkbox("Lenses' part alone", &d.lenses), ImGui::SameLine(0, 36), ImGui::TextDisabled("a saving: what no lens shows is not drawn");
            if (on == &d.effects.round_smoke) ImGui::SameLine(0, 0), ImGui::Checkbox("Steady smoke", &d.effects.steady_smoke), ImGui::SameLine(0, 36), ImGui::TextDisabled("goes evenly; off: as the game's frames come");
            if (on == &d.effects.flare_smoke) ImGui::SameLine(0, 0), ImGui::Checkbox("Smoke stays", &d.effects.smoke_stays), ImGui::SameLine(0, 36), ImGui::TextDisabled("each card as it began; off: a cloud turns after you");
        }
        if (thinner != thin) d.quality.smoke = thinner ? kQuest.smoke : 0, d.quality.puffs = thinner ? kQuest.puffs : 1, d.quality.least_smoke = thinner ? kQuest.least_smoke : 1;
        ImGui::TextDisabled("Each off: what it costs. Bounce light, shadows and reflections are under Light.");
    } else if (tab_ == 2) {
        row("Walk towards");
        ImGui::PushID("walk");
        for (int n = 0; n < 3; n++) if (choice(n == 0 ? "Head" : n == 1 ? "Off hand" : "Primary hand", d.comfort.walk_by == n)) d.comfort.walk_by = n;
        ImGui::PopID();
        ImGui::NewLine();
        row("  Dead zone");
        ImGui::SliderFloat("##straight", &d.comfort.straight, 0, 30, "straight within %.0f degrees", ImGuiSliderFlags_AlwaysClamp);
        row("Turning");
        ImGui::PushID("turning");
        if (choice("Snap", d.comfort.snap)) d.comfort.snap = true;
        if (choice("Smooth", !d.comfort.snap)) d.comfort.snap = false;
        ImGui::PopID();
        ImGui::NewLine();
        if (d.comfort.snap) {
            row("  Step");
            ImGui::PushID("step");
            for (int n : {15, 30, 45, 60, 90}) if (choice(std::to_string(n).c_str(), int(d.comfort.step + 0.5f) == n)) d.comfort.step = float(n);
            ImGui::PopID();
            ImGui::NewLine();
        } else {
            row("  Speed");
            ImGui::SliderFloat("##turn", &d.comfort.turn_speed, 30, 300, "%.0f degrees a second", ImGuiSliderFlags_AlwaysClamp);
        }
        row("Own body");
        ImGui::Checkbox("##body", &d.comfort.body);
        ImGui::SameLine(0, 36), ImGui::Checkbox("Hands", &d.comfort.hands);
        ImGui::SameLine(0, 108), ImGui::TextUnformatted("Sound"), ImGui::SameLine(0, 36); // (no room for one more row)
        ImGui::PushID("sound");
        if (choice("Stereo", !d.sound.spatial)) d.sound.spatial = false;
        if (choice("Spatial", d.sound.spatial)) d.sound.spatial = true;
        ImGui::PopID();
        ImGui::NewLine();
        row("Scenes");
        ImGui::Checkbox("Told with a blink", &d.comfort.blink);
        ImGui::SameLine(0, 36), ImGui::Checkbox("Cards by hand", &d.comfort.cards);
        ImGui::SameLine(0, 36), ImGui::Checkbox("Loose things", &d.comfort.things);
        row("Pockets");
        ImGui::Checkbox("Their things pulse", &d.comfort.calls);
        ImGui::SameLine(0, 36);
        if (bool tell = !d.comfort.knows_stash; ImGui::Checkbox("Teach the chest (until one is put there)", &tell)) d.comfort.knows_stash = !tell;
        row("Flares");
        ImGui::Checkbox("In the own hand", &d.comfort.flares);
        ImGui::SameLine(0, 36);
        if (ImGui::Button("One more, in the hand")) flare_ = true;
        ImGui::SameLine(0, 36);
        if (bool tell = !d.comfort.knows_flares; ImGui::Checkbox("Hint", &tell)) d.comfort.knows_flares = !tell;
        row("The wheel");
        ImGui::Checkbox("At the hand (hold B or Y)", &d.comfort.wheel);
        ImGui::SameLine(0, 36), ImGui::Checkbox("Its ray", &d.comfort.wheel_ray), ImGui::SameLine(0, 36), ImGui::Checkbox("Faces the hand", &d.comfort.wheel_to_hand);
        row("Ladders");
        ImGui::Checkbox("Hand over hand", &d.comfort.ladders);
        ImGui::SameLine(0, 36), ImGui::TextUnformatted("Teleport"), ImGui::SameLine(0, 16);
        ImGui::PushID("ladder");
        if (choice("Shift", d.comfort.ladder_shift)) d.comfort.ladder_shift = true;
        if (choice("Blink", !d.comfort.ladder_shift)) d.comfort.ladder_shift = false;
        ImGui::PopID();
        ImGui::NewLine();
        row("Hands tipped");
        ImGui::SliderFloat("##lean", &d.comfort.hand_lean, -10, 60, "%.0f degrees back", ImGuiSliderFlags_AlwaysClamp);
        row("Hand size");
        ImGui::SliderFloat("##size", &d.comfort.hand_size, 0.8f, 1.5f, "%.2f of the game's", ImGuiSliderFlags_AlwaysClamp);
    }
    if (tab_ == 4) {
        ImGui::Checkbox("With its opening scene", &intro_);
        ImGui::SameLine(0, 36), ImGui::TextDisabled(facts.starts.empty() ? "Only as the game runs." : "On a copy of the saves: not kept.");
        for (size_t i = 0; i < facts.starts.size(); i++) {
            if (i % 4) ImGui::SameLine();
            if (ImGui::Button(kLevelStarts[facts.starts[i]].shown, {296, 0})) jump_ = facts.starts[i];
        }
    }
    ImGui::SetCursorPosY(io.DisplaySize.y - 64); // (in one place, whatever is above)
    if (ImGui::Button("Defaults")) d = {}, scale_ = 0;
    ImGui::SameLine(at), ImGui::AlignTextToFramePadding(), ImGui::TextDisabled("Kept for the next start. Closed as it was opened.");
    ImGui::PopItemWidth();
    ImGui::End();
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
    return !(d == before);
}

} // namespace iso
