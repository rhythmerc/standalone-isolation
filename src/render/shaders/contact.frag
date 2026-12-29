#version 450
// Contact shade (TemporalOptions::contact; docs/RENDERER.md, "Contact shade"): how much what stands close by keeps light from a place, from the frame's depths alone, half as large a side.
// Reversed depth goes evenly over a flat surface on the screen, however aslant it is seen. So of two places as far to either side of a pixel, the mean is the pixel's own depth where all is flat, and
// nearer where something rises beside it: no normals, and no surface shades itself.
layout(location = 0) flat in int v_layer;
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth (reversed: 0 nothing drawn)
layout(set = 3, binding = 0) uniform Contact {
    vec4 part;  // where in the frame it was drawn: its top left, its bottom right pixel
    vec4 depth; // depth = x + y / metres; a metre's pixels, a metre off; the most pixels it looks aside
    vec4 how;   // how strong, how far it reaches (metres), which of sixteen this frame is, which of a texel's four pixels it takes
};
layout(location = 0) out mediump float o_open;

float at(ivec2 p) { return texelFetch(u_color, ivec3(clamp(p, ivec2(part.xy), ivec2(part.zw)), v_layer), 0).a - depth.x; }

void main() {
    o_open = 1.0;
    const ivec2 texel = ivec2(gl_FragCoord.xy), here = ivec2(part.xy) + texel * 2 + ivec2(how.w) % ivec2(2, 4) / ivec2(1, 2); // (of the four pixels a texel stands for another in each frame, or edges had its steps)
    const float own = at(here);
    if (own + depth.x <= 0.0) return;
    const float away = depth.y / own, pixels = min(how.y * depth.z / away, depth.w), metre = away / depth.z; // (a pixel's metres)
    if (pixels < 2.0) return;
    // Four pairs a frame, each way at a reach of its own. Over sixteen frames, and four texels side by side, every way has every reach there is, a tenth of it to all of it, the near ones oftener (even steps
    // of its logarithm): the look at this picture mixes the texels, and the smoothing over time the frames. With each way kept to a few reaches a thin thing, a pen, had prints of itself on either side, as far off as those.
    const int beside = (texel.x & 1) + 2 * (texel.y & 1), frame = int(how.z), turn = (beside + frame) & 3, shift = (frame >> 2) + beside, part_of = ((frame >> 2) + 2 * beside + 3 * turn) & 3;
    vec2 way = vec2(cos(float(turn) * 0.19635), sin(float(turn) * 0.19635));
    mediump float shut = 0.0;
    for (int k = 0; k < 4; k++) {
        const float reach = max(pixels * exp2(-3.3219 * (float((k + shift) & 3) + (float(part_of) + 0.5) * 0.25) * 0.25), 1.0);
        const ivec2 o = ivec2(round(way * reach));
        const float rises = away * ((at(here + o) + at(here - o)) / (2.0 * own) - 1.0), wide = max(length(vec2(o)), 1.0) * metre;
        // (What a half float's steps make of a flat surface does not count, nor what is far before this place: a hand before a wall.)
        const float much = clamp(2.0 * (rises / wide - 0.04 - 0.0007 * away / wide), 0.0, 1.0);
        shut += much * (1.0 - smoothstep(0.5, 1.25, rises / how.y));
        way = vec2(way.x - way.y, way.x + way.y) * 0.70710678;
    }
    o_open = 1.0 - min(shut * 0.25 * how.x, 0.9);
}
