#pragma once

namespace iso {

// What can be left out, to see what it costs (the debug panel's "Effects").
struct Effects {
    bool particles = true; // water, smoke
    bool smoke_shadows = true; // the lamps' in them
    bool fog = true, shafts = true;
    bool clothes = true;   // their dirt, wear, folds and fuzz
    bool probes = true;    // the light that goes round, on what is in no lightmap
    bool operator==(const Effects&) const = default;
};

} // namespace iso
