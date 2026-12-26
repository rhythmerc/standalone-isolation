#version 450
// A beam of light in dusty air: it only adds to what is behind it.
#extension GL_GOOGLE_include_directive : require
precision highp float;
#include "haze.glsl"
layout(location = 0) in vec4 v_uv;
layout(location = 1) in mediump vec4 v_light;
layout(location = 2) flat in mediump vec2 v_more;
layout(location = 3) flat in int v_view;
layout(location = 0) out mediump vec4 o_color; // light, not toned; it hides nothing
layout(set = 2, binding = 0) uniform mediump sampler2D t_dust;
layout(set = 2, binding = 1) uniform mediump sampler2D t_beam;
layout(set = 2, binding = 2) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
FRAME;

void main() {
    const mediump vec4 beam = texture(t_beam, v_uv.xy);
    const mediump float dust = texture(t_dust, v_uv.zw).g;
    mediump float much = clamp(dust * dust * beam.a, 0.0, 1.0) * v_light.a;
    if (v_more.y > 0.0) much *= 0.5 - 0.5 * cos(3.14159274 * clamp((BEHIND(v_view) - 1.0 / gl_FragCoord.w) * v_more.y, 0.0, 1.0));
    o_color = vec4(beam.rgb * beam.rgb * v_light.rgb * min(much * v_more.x, 1.0), 0.0);
}
