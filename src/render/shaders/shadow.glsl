// How much of a lamp's light gets to a place: its map (render/shadow_maps.h) asked a little off the surface, by the map's texel there,
// so that the surface does not shade itself. `way`: from the place to the lamp; `off`: the surface's normal, to the lamp's side.
float shadow_depth(float ahead, float begin, float end) { const float n = max(begin, 0.05); return end / (end - n) * (1.0 - n / ahead); }
vec3 shadow_at(vec3 way, vec3 off, vec3 across, vec3 up, vec3 along, float begin, float end) { // on the map; the depth
    const vec3 from = way - off;
    const float ahead = max(-dot(from, along), 1e-3);
    return vec3(vec2(-dot(from, across), dot(from, up)) / ahead * 0.5 + 0.5, shadow_depth(ahead, begin, end));
}
