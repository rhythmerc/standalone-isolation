#version 450
// Space warp's motion and depth (Temporal::motion) from the frame's depths: the world stands still, so where a texel was
// follows from its depth. The nearest thing within a texel around is taken, so that the warp stretches what is behind an
// edge and not the edge (open-ac's docs/SPACE_WARP.md).
layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // alpha: the depth (reversed: 0 nothing drawn)
layout(set = 3, binding = 0) uniform Motion {
    mat4 was_at[2]; // clip space this frame -> the last
    vec4 texel;     // one over this picture's size
    vec4 part;      // where in u_color the frame was drawn: its top left and its size, of all of it
    vec4 inside;    // and what may be looked at, half a pixel in
};
layout(location = 0) out vec4 o_motion;

void main() {
    const vec2 uv = gl_FragCoord.xy * texel.xy;
    float depth = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const vec4 d = textureGather(u_color, vec3(clamp(part.xy + (uv + vec2(x, y) * texel.xy * 0.75) * part.zw, inside.xy, inside.zw), float(v_layer)), 3);
            depth = max(depth, max(max(d.x, d.y), max(d.z, d.w)));
        }
    const vec4 last = was_at[v_layer] * vec4(v_ndc, depth, 1.0);
    o_motion = vec4(vec3(v_ndc, depth) - last.xyz / last.w, 0.0);
    gl_FragDepth = depth;
}
