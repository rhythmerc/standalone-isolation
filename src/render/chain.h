#pragma once

#include "formats/level.h"

#include <algorithm>
#include <vector>

namespace iso {

// What an object draws: its parts, and which of them at what distance from its models that have LODs (`heads`: each one's first).
struct Chosen { int renderable; float from, to; int head; }; // (head -1: a model without LODs; `to` is then how far off it is to be seen, 0: from everywhere)
struct Chain { std::vector<Chosen> parts; std::vector<const Submesh*> heads; };
template <typename Usable> Chain chain(const Level& level, int first_part, int count, Usable usable) {
    Chain out;
    auto submesh = [&](const Renderable& r) { return r.model_source == 0 && r.model >= 0 ? &level.submeshes[size_t(r.model)] : nullptr; };
    auto place = [&](int renderable, int head, float from, float to) {
        if (!usable(renderable)) return false;
        out.parts.push_back({renderable, from, to, head});
        return true;
    };
    float until = 0;
    int goes_on = -1; // the next part of the same model without LODs
    for (int k = 0; k < count; k++) {
        const Renderable& r = level.renderables[size_t(first_part + k)];
        const Submesh* s = submesh(r);
        if (!r.lod_count || !s) {
            if (!s || r.model != goes_on) until = s && s->lod_max < 1000 && s->name != "HEAD" ? s->lod_max : 0; // (only the first says it; Foster's head has its LOD beside it, tied to nothing: it stays)
            goes_on = s ? s->next_model : -1;
            place(first_part + k, -1, 0, until);
            continue;
        }
        // The first part of a model with LODs, the nearest LOD's others after it; its list has the other LODs' parts
        // one LOD after another. A LOD's first part has its range, and each leads to the next until the last.
        const int head = int(out.heads.size());
        out.heads.push_back(s);
        const size_t first = out.parts.size();
        float from = 0, to = s->lod_max, reached = 0;
        place(first_part + k, head, from, to);
        for (; s->next_model >= 0 && k + 1 < count && level.renderables[size_t(first_part + k + 1)].model == s->next_model; k++) {
            place(first_part + k + 1, head, from, to);
            s = submesh(level.renderables[size_t(first_part + k + 1)]);
        }
        if (out.parts.size() > first) reached = to;
        bool starts = true;
        for (int q = 0; q < r.lod_count; q++) {
            const Submesh* ls = submesh(level.renderables[size_t(r.lod_first + q)]);
            if (!ls) continue;
            if (starts) from = ls->lod_min, to = ls->lod_max;
            starts = ls->next_model < 0;
            if (ls->flags & (1u << 5 | 1u << 6)) continue; // for bullets, for shadows
            if (place(r.lod_first + q, head, from, to)) reached = std::max(reached, to);
        }
        for (size_t i = first; i < out.parts.size(); i++) if (out.parts[i].to >= reached) out.parts[i].to = 1e9f; // (the last one there is stays)
    }
    return out;
}

} // namespace iso
