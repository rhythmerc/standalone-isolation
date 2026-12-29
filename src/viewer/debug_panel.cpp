#include "viewer/debug_panel.h"
#include "viewer/levels.h"

#include <imgui.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cfloat>

namespace iso {

std::vector<std::string> Display::options() const {
    std::vector<std::string> all = {"--msaa", std::to_string(msaa), taa ? "--taa" : "--no-taa", upscale ? "--upscale" : "--no-upscale", "--taa-fall", std::to_string(fall), "--taa-blend", std::to_string(blend), "--eye-scale", std::to_string(scale), dynamic ? "--dynamic" : "--no-dynamic", "--dynamic-least", std::to_string(least),
            "--sharpen", sharpening == Sharpening::Rcas ? "rcas" : sharpening == Sharpening::Qsr ? "qsr" : "off", "--rcas", std::to_string(rcas), qsr_quality ? "--qsr-quality" : "--qsr-fast",
            space_warp ? "--space-warp" : "--no-space-warp", "--foveation", std::to_string(foveation), "--grade", graded ? "game" : "plain", "--reflections", reflections == 0 ? "off" : reflections == 1 ? "game" : "room",
            "--smoke-depths", std::to_string(depths), "--sparks", std::to_string(sparks), "--fog-first", std::to_string(int(fog_first)), "--smoke-first", std::to_string(int(smoke_first)), "--contact", std::to_string(contact), "--contact-reach", std::to_string(contact_reach), "--forms", std::to_string(forms), "--dynamic-room", std::to_string(room), "--particles", std::to_string(quality.particles), "--anisotropy", std::to_string(quality.anisotropy), "--cell-lamps", std::to_string(quality.lamps), "--lamp-map", std::to_string(quality.lamp_map), "--samples", std::to_string(quality.samples), "--smoke-cover", std::to_string(quality.smoke), "--least-smoke", std::to_string(quality.least_smoke), "--puffs", std::to_string(quality.puffs), "--lamp-turns", quality.lamp_turns ? "1" : "0", "--coarse-edges", quality.coarse_edges ? "1" : "0", "--smallest", std::to_string(quality.smallest), "--movement", quality.movement ? "whole" : "half", "--glow", std::to_string(quality.glow), "--flare-parts", std::to_string(effects.flare), "--bounce", bounce ? "1" : "0", "--turn", comfort.snap ? "snap" : "smooth", "--turn-step", std::to_string(comfort.step), "--turn-speed", std::to_string(comfort.turn_speed), comfort.body ? "--body" : "--no-body", comfort.hands ? "--hands" : "--no-hands", comfort.blink ? "--blink" : "--no-blink", comfort.cards ? "--cards" : "--no-cards", comfort.things ? "--things" : "--no-things", comfort.flares ? "--flares" : "--no-flares", comfort.own_flares ? "--own-flares" : "--game-flares", "--eyes-standing", std::to_string(comfort.standing), "--eyes-crouched", std::to_string(comfort.crouched), "--eyes-crawling", std::to_string(comfort.crawling), "--hand-lean", std::to_string(comfort.hand_lean), "--hand-size", std::to_string(comfort.hand_size),
            "--refresh", std::to_string(refresh), "--creak-loud", std::to_string(comfort.creak_loud), torch ? "--torch" : "--no-torch", "--walk-straight", std::to_string(comfort.straight), "--walk-by", comfort.walk_by == 0 ? "head" : comfort.walk_by == 1 ? "off" : "primary", "--shadows", shadows.lamps ? "1" : "0", "--torch-shadows", shadows.torch ? "1" : "0", "--torch-map", std::to_string(shadows.torch_side), "--shadow-filter", shadows.filter ? "soft" : "sharp"};
    const std::pair<const char*, bool> on[] = {{"--no-particles", effects.particles}, {"--no-smoke-shadows", effects.smoke_shadows}, {"--no-steady-smoke", effects.steady_smoke}, {"--no-labels", effects.labels}, {"--round-smoke", !effects.round_smoke}, {"--flare-smoke", !effects.flare_smoke}, {"--no-fog", effects.fog}, {"--no-shafts", effects.shafts}, {"--no-mixed", mixed}, {"--no-lenses", lenses}, {"--no-smoke-stays", effects.smoke_stays}, {"--no-clothes", effects.clothes}, {"--no-probes", effects.probes}, {"--no-helmet-shade", effects.helmet}, {"--no-housings", effects.housings}, {"--no-planets", effects.planets}, {"--no-watch", effects.watch}, {"--no-air", effects.air}, {"--no-face-shade", effects.face_shade}, {"--flat-scenes", !comfort.flat}, {"--no-ladders", comfort.ladders}, {"--no-solid-ladders", comfort.ladder_solid}, {"--ladder-shift", !comfort.ladder_shift}, {"--crawl", !comfort.vents}, {"--crawl-stick", !comfort.vent_stick}, {"--knows-vents", !comfort.knows_vents}, {"--no-wheel", comfort.wheel}, {"--no-wheel-ray", comfort.wheel_ray}, {"--no-creaks", comfort.creaks}, {"--wheel-to-eyes", comfort.wheel_to_hand}, {"--no-calls", comfort.calls}, {"--knows-flares", !comfort.knows_flares}, {"--knows-stash", !comfort.knows_stash}};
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

    static constexpr const char* kPages[] = {"Picture", "Speed", "Light", "Surfaces", "Smoke, fog", "Walking", "Hands", "Carrying", "Places", "Levels"};
    constexpr float kSide = 226, kFoot = 72, kAt = 240, kWide = 430, kApart = 36;
    const std::string page = kPages[tab_];
    // Where each thing is, by its page and name: for who works the panel without eyes (panel_check).
    const auto mark = [&](const std::string& name) {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        if (places) (*places)[name] = {a.x, a.y, b.x, b.y};
    };

    const float top = ImGui::GetCursorPosY();
    ImGui::BeginChild("pages", {kSide, io.DisplaySize.y - top - kFoot});
    for (int n = 0; n < int(std::size(kPages)); n++) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(n == tab_ ? ImGuiCol_ButtonActive : ImGuiCol_FrameBg));
        if (ImGui::Button(kPages[n], {kSide - 12, 0})) tab_ = n, scale_ = 0;
        mark(kPages[n]);
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("page", {0, io.DisplaySize.y - top - kFoot});
    ImGui::PushItemWidth(kWide);

    // The rows: a name, what is set, and what that is good for.
    bool cut = false; // some words do not fit
    const float left = ImGui::GetCursorScreenPos().x, right = left + ImGui::GetContentRegionAvail().x;
    const auto row = [&](const char* name) { ImGui::AlignTextToFramePadding(), ImGui::TextUnformatted(name), cut |= ImGui::GetItemRectMax().x > left + kAt - 4, ImGui::SameLine(kAt); };
    const auto hint = [&](const char* what) { if (*what) ImGui::SameLine(0, kApart), ImGui::TextDisabled("%s", what), cut |= ImGui::GetItemRectMax().x > right; };
    const auto toggle = [&](const char* name, bool* on, const char* what = "") {
        row(name);
        ImGui::PushID(name);
        const bool changed = ImGui::Checkbox("##on", on);
        mark(page + "/" + name), ImGui::PopID(), hint(what);
        return changed;
    };
    const auto also = [&](const char* name, bool* on) { // another on the same row
        ImGui::SameLine(0, kApart);
        const bool changed = ImGui::Checkbox(name, on);
        return mark(page + "/" + name), changed;
    };
    struct Choice { const char* name; bool on, can = true; };
    const auto choose = [&](const char* name, std::initializer_list<Choice> all) { // the one that was taken, or -1
        row(name);
        ImGui::PushID(name);
        int taken = -1, n = 0;
        for (const Choice& c : all) {
            if (n) ImGui::SameLine(0, kApart);
            ImGui::BeginDisabled(!c.can);
            if (ImGui::RadioButton(c.name, c.on)) taken = n;
            mark(page + "/" + name + "/" + c.name), ImGui::EndDisabled(), n++;
        }
        ImGui::PopID();
        return taken;
    };
    // `times`: of what is kept, as it is told; by steps of `step` of those.
    const auto slide = [&](const char* name, float* value, float least, float most, const char* format, float times = 1, float step = 0) {
        row(name);
        ImGui::PushID(name);
        float told = *value * times;
        const bool changed = ImGui::SliderFloat("##of", &told, least, most, format, ImGuiSliderFlags_AlwaysClamp);
        if (changed) *value = (step > 0 ? float(int(told / step + (told < 0 ? -0.5f : 0.5f))) * step : told) / times;
        mark(page + "/" + name), ImGui::PopID();
        return changed;
    };
    const auto group = [&](const char* name) { ImGui::SeparatorText(name); };

    if (page == "Picture") {
        const auto msaa = [&](int n) { return std::find(facts.msaa.begin(), facts.msaa.end(), n) != facts.msaa.end(); };
        if (const int n = choose("MSAA", {{"Off", d.msaa == 1, msaa(1)}, {"2x", d.msaa == 2, msaa(2)}, {"4x", d.msaa == 4, msaa(4)}}); n >= 0) d.msaa = 1 << n;
        toggle("TAA", &d.taa);
        ImGui::BeginDisabled(!d.taa);
        also("Upscale", &d.upscale), hint("to the size shown, from any");
        slide("  Sharpness", &d.fall, 0.5f, 20, "%.1f");
        slide("  New frame", &d.blend, 3, 30, "%.0f%%", 100), hint("less: steadier");
        ImGui::EndDisabled();
        if (const int n = choose("Sharpening", {{"Off", d.sharpening == Sharpening::Off}, {"RCAS", d.sharpening == Sharpening::Rcas}, {"QSR", d.sharpening == Sharpening::Qsr, facts.qsr}}); n >= 0) d.sharpening = Sharpening(n);
        if (d.sharpening == Sharpening::Qsr) {
            if (const int n = choose("  Its filter", {{"Fast", !d.qsr_quality}, {"Quality", d.qsr_quality}}); n >= 0) d.qsr_quality = n;
        } else {
            ImGui::BeginDisabled(d.sharpening == Sharpening::Off);
            slide("  Strength", &d.rcas, 0, 100, "%.0f%%", 100);
            ImGui::EndDisabled();
        }
        if (const int n = choose("Colours", {{"The game's", d.graded}, {"Plain", !d.graded}}); n >= 0) d.graded = n == 0;
    } else if (page == "Speed") {
        // (Set when it is let go: the frame's pictures are made again.)
        float scale = scale_ > 0 ? scale_ : d.scale;
        if (slide("Resolution", &scale, 50, 150, "%.0f%%", 100, 5)) scale_ = scale;
        const bool holds = ImGui::IsItemActive();
        ImGui::SameLine(0, 20), ImGui::TextDisabled("%.0f x %.0f", double(float(facts.width) * scale), double(float(facts.height) * scale));
        if (scale_ > 0 && !holds) d.scale = scale_, scale_ = 0;
        slide("  At least", &d.least, 50, 130, "%.0f%%", 100, 5);
        also("Dynamic", &d.dynamic), ImGui::SameLine(0, 14), ImGui::TextDisabled("now %.0f%%", double(facts.now * 100)), cut |= ImGui::GetItemRectMax().x > right;
        toggle("Space warp", &d.space_warp);
        ImGui::SameLine(0, kApart), ImGui::TextDisabled("%d drawn of %d shown", d.space_warp || facts.half_rate ? d.refresh / 2 : d.refresh, d.refresh);
        row("Refresh rate");
        for (const int n : facts.rates) {
            const std::string name = std::to_string(n);
            if (ImGui::RadioButton(name.c_str(), d.refresh == n)) d.refresh = n;
            mark("Speed/Refresh rate/" + name), ImGui::SameLine(0, kApart);
        }
        ImGui::NewLine();
        if (const int n = choose("Foveation", {{"Off", d.foveation == 0}, {"Low", d.foveation == 1}, {"Medium", d.foveation == 2}, {"High", d.foveation == 3}}); n >= 0) d.foveation = n;
        if (const int n = choose("Quality", {{"Headset's", d.quality == kQuest}, {"PC's", d.quality == kPc}}); n >= 0) d.quality = n ? kPc : kQuest;
        hint("water, maps, savings");
        toggle("Lenses' part", &d.lenses, "what no lens shows is not drawn");
        toggle("Shadow turns", &d.quality.lamp_turns, "moving shadows every other frame");
        bool thinner = d.quality.puffs < 1 || d.quality.least_smoke < 1, shorter = d.quality.glow < 1, at_hand = d.depths == 3;
        if (toggle("Thinner smoke", &thinner, "where much of it is in view")) d.quality.smoke = thinner ? kQuest.smoke : 0, d.quality.puffs = thinner ? kQuest.puffs : 1, d.quality.least_smoke = thinner ? kQuest.least_smoke : 1;
        if (toggle("Short glow", &shorter, "a flare's, where it is faintest")) d.quality.glow = shorter ? kQuest.glow : 1;
        toggle("Coarse edges", &d.quality.coarse_edges, "away from the middle; no saving so far");
        if (toggle("Depths at hand", &at_hand, "for smoke; no saving so far")) d.depths = at_hand ? 3 : 1;
    } else if (page == "Light") {
        if (const int n = choose("Reflections", {{"Off", d.reflections == 0}, {"Game's", d.reflections == 1}, {"In the room", d.reflections == 2}}); n >= 0) d.reflections = n;
        toggle("Bounce light", &d.bounce, "light that goes round");
        toggle("Things lit", &d.effects.probes, "and people, by the walls about them");
        toggle("Shadows", &d.shadows.lamps);
        if (const int n = choose("  Edges", {{"Sharp", d.shadows.filter == 0}, {"Soft", d.shadows.filter != 0}}); n >= 0) d.shadows.filter = n;
        bool contact = d.contact > 0;
        if (toggle("Contact shade", &contact, "dark where things stand on others")) d.contact = contact ? 1.0f : 0.0f;
        ImGui::BeginDisabled(!contact);
        slide("  How dark", &d.contact, 25, 300, "%.0f%%", 100, 5), slide("  How far", &d.contact_reach, 2, 40, "%.0f cm", 100, 1);
        ImGui::EndDisabled();
        group("The torch");
        toggle("Lit", &d.torch, "in the right hand; until she has her own");
        toggle("Its shadows", &d.shadows.torch);
        const bool can = d.shadows.torch;
        if (const int n = choose("  Their map", {{"512", d.shadows.torch_side == 512, can}, {"1024", d.shadows.torch_side == 1024, can}, {"2048", d.shadows.torch_side == 2048, can}}); n >= 0) d.shadows.torch_side = 512 << n;
    } else if (page == "Surfaces") {
        toggle("Clothes", &d.effects.clothes, "their dirt, wear, folds and fuzz");
        toggle("Face shade", &d.effects.face_shade, "the dark about eyes and mouths");
        toggle("Helmet shade", &d.effects.helmet, "lamps get in by its window alone");
        toggle("Lamp housings", &d.effects.housings, "warning lights light their own");
        toggle("Planet", &d.effects.planets, "outside the windows, with its glow and sun");
        toggle("Names", &d.effects.labels, "over the things in the dev room");
    } else if (page == "Smoke, fog") {
        toggle("Water, smoke", &d.effects.particles);
        toggle("  In shadow", &d.effects.smoke_shadows, "by the lamps' shadows");
        toggle("  Smoothed", &d.smoke_first, "no steps where it ends at a thing");
        toggle("  Steady", &d.effects.steady_smoke, "off: as the game's frames come");
        toggle("  Stays", &d.effects.smoke_stays, "off: a cloud turns after you");
        toggle("  Round", &d.effects.round_smoke);
        toggle("  Flares'", &d.effects.flare_smoke, "white, and at arm's length");
        slide("  Water's size", &d.quality.particles, 25, 100, "%.0f%% of the size shown", 100, 5);
        toggle("Fog", &d.effects.fog);
        toggle("Light shafts", &d.effects.shafts);
        toggle("Lamps' beams", &d.effects.air, "in the air, of the few that have one");
        toggle("Fog smoothed", &d.fog_first, "no steps where it ends; off: a saving");
        toggle("Mixed as light", &d.mixed, "smoke and fog; off: as colours");
    } else if (page == "Walking") {
        if (const int n = choose("Walk towards", {{"Head", d.comfort.walk_by == 0}, {"Off hand", d.comfort.walk_by == 1}, {"Primary hand", d.comfort.walk_by == 2}}); n >= 0) d.comfort.walk_by = n;
        slide("Dead zone", &d.comfort.straight, 0, 30, "straight within %.0f degrees");
        if (const int n = choose("Turning", {{"Snap", d.comfort.snap}, {"Smooth", !d.comfort.snap}}); n >= 0) d.comfort.snap = n == 0;
        if (d.comfort.snap) {
            const auto is = [&](int n) { return int(d.comfort.step + 0.5f) == n; };
            if (const int n = choose("  Step", {{"15", is(15)}, {"30", is(30)}, {"45", is(45)}, {"60", is(60)}, {"90", is(90)}}); n >= 0) d.comfort.step = n < 4 ? 15.0f * float(n + 1) : 90.0f;
        } else slide("  Speed", &d.comfort.turn_speed, 30, 300, "%.0f degrees a second");
        group("How high the eyes are over her feet");
        slide("Standing", &d.comfort.standing, 130, 175, "%.0f cm", 100, 1), hint("the game's: 157");
        slide("Crouched", &d.comfort.crouched, 60, 110, "%.0f cm", 100, 1), hint("the game's: 95");
    } else if (page == "Hands") {
        toggle("Her hands", &d.comfort.hands, "where the controllers are");
        toggle("Her watch", &d.effects.watch, "shows her health; off: as the game has it");
        toggle("Own body", &d.comfort.body);
        slide("Tipped", &d.comfort.hand_lean, -10, 60, "%.0f degrees back");
        slide("Size", &d.comfort.hand_size, 0.8f, 1.5f, "%.2f of the game's");
        group("What they do");
        toggle("Loose things", &d.comfort.things, "taken in the hand, and thrown");
        toggle("Cards", &d.comfort.cards, "put in by hand");
        toggle("Creaks", &d.comfort.creaks, "levers and doors are heard as they move");
        slide("How loud", &d.comfort.creak_loud, 0, 1, "%.2f");
    } else if (page == "Carrying") {
        bool chest = !d.comfort.knows_stash, how = !d.comfort.knows_flares;
        toggle("Pulse", &d.comfort.calls, "what goes into her pockets, where it lies");
        if (toggle("Teach the chest", &chest, "until something has been put there")) d.comfort.knows_stash = !chest;
        group("Flares");
        toggle("In the hand", &d.comfort.flares, "off: the game's own way");
        toggle("Ours", &d.comfort.own_flares, "one can burn in each hand; off: the old way");
        if (toggle("Hint", &how, "how to light one, until one was lit")) d.comfort.knows_flares = !how;
        row("");
        if (ImGui::Button("One more, in the hand")) flare_ = true;
        mark("Carrying/One more");
        group("The wheel");
        toggle("At the hand", &d.comfort.wheel, "hold B or Y; off: on the game's screen");
        toggle("Its ray", &d.comfort.wheel_ray);
        toggle("Faces the hand", &d.comfort.wheel_to_hand, "off: the eyes");
    } else if (page == "Places") {
        toggle("Scenes", &d.comfort.blink, "told with a blink; off: as the game has them");
        toggle("On a screen", &d.comfort.flat, "a flat one, for what moves her head");
        group("Ladders");
        toggle("Hand over hand", &d.comfort.ladders, "off: by the button");
        toggle("Stop a hand", &d.comfort.ladder_solid, "an open one, at the rungs and rails");
        if (const int n = choose("Teleport", {{"Shift", d.comfort.ladder_shift}, {"Blink", !d.comfort.ladder_shift}}); n >= 0) d.comfort.ladder_shift = n == 0;
        group("Vents");
        bool shown = !d.comfort.knows_vents;
        toggle("Pulled along", &d.comfort.vents, "in and through by hand; off: she walks");
        toggle("Stick too", &d.comfort.vent_stick);
        if (toggle("Show the floor", &shown, "two hands on it, until both were done")) d.comfort.knows_vents = !shown;
        slide("Eyes in one", &d.comfort.crawling, 0.45f, 0.87f, "%.2f m up");
    } else {
        ImGui::Checkbox("With its opening scene", &intro_);
        mark("Levels/With its opening scene"), hint(facts.starts.empty() ? "only as the game runs" : "on a copy of the saves: not kept");
        if (facts.dev_room) {
            if (ImGui::Button("To the entrance")) entrance_ = true;
            mark("Levels/To the entrance"), hint("of the dev room, out of wherever you are stuck");
        }
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4, 4}), ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {8, 7});
        for (size_t i = 0; i < facts.starts.size(); i++) {
            if (i % 3) ImGui::SameLine();
            const char* const name = kLevelStarts[facts.starts[i]].shown;
            if (ImGui::Button(name, {318, 0})) jump_ = facts.starts[i];
            mark(std::string("Levels/") + name);
        }
        ImGui::PopStyleVar(2);
    }
    fits_ = ImGui::GetScrollMaxY() <= 0 && !cut;
    ImGui::PopItemWidth();
    ImGui::EndChild();

    ImGui::SetCursorPosY(io.DisplaySize.y - 64); // (in one place, whatever is above)
    if (ImGui::Button("Defaults", {kSide - 12, 0})) d = {}, scale_ = 0;
    mark("Defaults");
    ImGui::SameLine(kSide + 26), ImGui::AlignTextToFramePadding(), ImGui::TextDisabled("Kept for the next start. Closed as it was opened.");
    ImGui::End();
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
    return !(d == before);
}

} // namespace iso
