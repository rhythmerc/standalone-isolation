#version 450
// Particles drawn smaller than what is shown (LevelRenderer::draw_over). DEPTH: first the frame's depths into that picture's own, so
// that what is hidden is never shaded; else the picture, added to a sharpened one (temporal.frag adds it by itself).
#extension GL_GOOGLE_include_directive : require
layout(location = 0) flat in int v_layer;
layout(set = 3, binding = 0) uniform Where { vec4 drawn, one; }; // DEPTH: where in the frame it was drawn: top left, size; one over this picture's size. Else the part of the picture that is used; one over the target's; z: 1 if that encodes sRGB itself
#ifdef DEPTH
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
void main() { gl_FragDepth = textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_layer)), 0.0).a; }
#else
layout(set = 2, binding = 0) uniform mediump sampler2DArray u_small;
layout(location = 0) out mediump vec4 o_color;
#include "curve.glsl"
void main() {
    mediump vec4 c = textureLod(u_small, vec3(gl_FragCoord.xy * one.xy * drawn.zw, float(v_layer)), 0.0);
    if (max(max(c.r, c.a), max(c.g, c.b)) < 0.0001) discard; // (a step the eye does not see, on black)
    const mediump float y = max(dot(c.rgb, BRIGHT), 1e-4);
    c.rgb *= curve(y) / y; // (kept as light)
    if (one.z < 0.5) c.rgb = pow(c.rgb, vec3(1.0 / 2.2));
    o_color = c;
}
#endif
