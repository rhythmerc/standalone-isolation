#version 450
// Particles drawn smaller than what is shown (LevelRenderer::draw_over). DEPTH: first the frame's depths into that picture's own, so
// that what is hidden is never shaded; else the picture, added to a sharpened one (temporal.frag adds it by itself).
#extension GL_GOOGLE_include_directive : require
layout(location = 0) flat in int v_layer;
layout(set = 3, binding = 0) uniform Where { vec4 drawn, one; }; // DEPTH: where in the frame it was drawn: top left, size; one over this picture's size. Else the part of the picture that is used; one over the target's; z: 1 if that encodes sRGB itself
#if defined(LAY)
// Smoke and fog onto the frame's own samples, before those are smoothed over time (TemporalOptions::smoke_first): where they end at a thing is then as smooth as the thing's edge.
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
layout(set = 2, binding = 1) uniform highp sampler2DArray u_added; // light, not toned; how much it hides
layout(set = 3, binding = 1) uniform Lay { vec4 part, added; };    // where in the frame it was drawn, its top left, its bottom right pixel; the part of u_added that is used; 1: mixed as light; 1: u_contact has something
layout(set = 2, binding = 2) uniform mediump sampler2DArray u_contact; // how much light gets into corners: that is under the smoke, too
layout(location = 0) out highp vec4 o_color;
#include "curve.glsl"
#include "small.glsl"
#include "contact.glsl"
void main() {
    highp vec4 c = texelFetch(u_color, ivec3(gl_FragCoord.xy, v_layer), 0);
    if (added.w > 0.5) c.rgb *= contact_at(gl_FragCoord.xy - part.xy, dot(c.rgb, vec3(0.25, 0.5, 0.25)), added.w);
    const vec4 s = added_at((gl_FragCoord.xy - part.xy) / (part.zw - part.xy + 1.0), c.a);
    o_color = c;
    if (max(s.a, max(s.r, max(s.g, s.b))) <= 0.0002) return;
    o_color.rgb = through(c.rgb, s);
    // (The smoothing is told by the depth's sign where smoke is that can be seen: two steps of 255, in about the display's space. Fog alone stands as still as what it lies over.)
    const vec3 by = abs(sqrt(max(o_color.rgb, vec3(0.0))) - sqrt(max(c.rgb, vec3(0.0))));
    if (max(by.r, max(by.g, by.b)) > 0.008) o_color.a = -max(c.a, 1e-7);
}
#elif defined(DEPTH) || defined(DEPTHS)
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
#ifdef DEPTHS
// The frame's depths alone, as small as that picture (TemporalOptions::small_depths). Each pixel of smoke, layer over layer, looked into the frame for what is behind it:
// four times as many pixels of four numbers each, and that, not the shading, was what the smoke's pass took its time for.
layout(location = 0) out highp float o_depth;
void main() { o_depth = textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_layer)), 0.0).a; }
#else
void main() { // (one.z: 1: from that picture of the depths alone)
    const highp vec4 t = textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_layer)), 0.0);
    gl_FragDepth = one.z > 0.5 ? t.r : t.a;
}
#endif
#else
layout(set = 2, binding = 0) uniform highp sampler2DArray u_small;
layout(location = 0) out vec4 o_color;
#include "curve.glsl"
void main() {
    vec4 c = textureLod(u_small, vec3(gl_FragCoord.xy * one.xy * drawn.zw, float(v_layer)), 0.0);
    if (max(max(c.r, c.a), max(c.g, c.b)) < 0.0001) discard; // (a step the eye does not see, on black)
    const float y = max(dot(c.rgb, BRIGHT), 1e-4);
    c.rgb *= curve(y) / y; // (kept as light)
    if (one.z < 0.5) c.rgb = pow(c.rgb, vec3(1.0 / 2.2));
    o_color = c;
}
#endif
