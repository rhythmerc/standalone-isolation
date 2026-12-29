#version 450
// Only ever over the finished frame, as landing.frag's OVER is: so it is as sharp as the picture is.

layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in float v_much;
layout(location = 2) in float v_depth;
layout(location = 3) flat in int v_view;
layout(location = 0) out vec4 o_color;
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
layout(set = 2, binding = 1) uniform sampler2D u_names;            // premultiplied
layout(set = 3, binding = 0) uniform Look { vec4 look; };          // y: the target encodes sRGB itself
layout(set = 3, binding = 1) uniform Frame { vec4 drawn, one; };   // (visor.frag's)

void main() {
    const vec4 name = texture(u_names, v_uv);
    if (v_depth * gl_FragCoord.w < textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_view)), 0.0).a) discard;
    vec3 color = name.rgb * 0.8;
    if (look.y < 0.5) color = pow(color, vec3(1.0 / 2.2));
    o_color = vec4(color, name.a) * v_much;
}
