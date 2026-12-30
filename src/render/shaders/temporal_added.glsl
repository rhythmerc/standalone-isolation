// What we lay on in the engine's pass that smooths the frame over time (its temporal.frag, which includes this; render/smoothing.h): particles, drawn small (particles.cpp), onto what is
// shown, not into the history; and fog, if it does not go onto the frame before (SmoothingOptions::smoke_first), onto the frame's samples. Here, as adding them over the whole picture in a draw
// of its own cost the Quest twice as much. compile_shaders.py has the engine's script make it; its names for the frame: u_color, part, v_layer.
layout(set = 2, binding = 4) uniform highp sampler2DArray u_added;
layout(set = 2, binding = 5) uniform highp sampler2DArray u_depths; // the depth the frame has at each of its texels' middles (particles_under.frag, DEPTHS), if `added.w`
layout(set = 2, binding = 6) uniform highp sampler2DArray u_haze; // fog and beams of light alone, as large as u_added
layout(set = 3, binding = 1) uniform Added {
    vec4 added; // the part of u_added that is used; 1: mixed as light; 1: u_depths is there
    vec4 haze;  // from the frame's pixels to u_haze's; 1: that has something
};
#include "curve.glsl"
#define OWN_DEPTHS
#include "small.glsl"

// Fog and beams go onto each of the frame's samples before they are blended with the last frames': they do not move by themselves, and where they end at a thing is then smoothed
// over time with the thing's edge. After it, that edge had the frame's own steps, twice as large as what is shown and more. The texel that a sample lies in looked behind itself at
// that very sample, or (the frame larger than that picture) at one beside it: so there is nothing to compare. (By the depths of the four about it this pass took 1.6 to 1.9 of the Quest's million cycles more, with the fog here or not: it is held by its registers.)
bool adds_to_frame() { return haze.z > 0.5; }
vec3 onto_frame(vec3 c, ivec2 at) {
    const mediump vec4 h = texelFetch(u_haze, ivec3((clamp(vec2(at), part.xy, part.zw) - part.xy + 0.5) * haze.xy, v_layer), 0);
    return c * (1.0 - h.a) + h.rgb; // (mixed as light already, where it was drawn: haze.glsl, LAY. Here that was three quarters of what fog cost, five times for each pixel shown.)
}
mediump vec3 onto_shown(mediump vec3 light, highp vec2 at, highp float depth) {
    const highp vec4 before_it = added_at(at, depth); // (what moves too fast for the smoothing, or all of it: smoke_first)
    if (max(before_it.a, max(before_it.r, max(before_it.g, before_it.b))) > 0.0002) light = through(light, before_it);
    return light;
}
