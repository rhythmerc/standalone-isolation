#version 450
// Names in the air over things, that face the eyes: src/render/labels.cpp.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
layout(set = 1, binding = 0) uniform Views { mat4 view_proj[2]; };
layout(set = 1, binding = 1) uniform Labels { vec4 eye, at[120], size[120]; }; // eye.w: rows of the picture; at.w: how much is seen; size: half its width and height (m), its share of the picture's width, up to where it is seen (m)
layout(location = 0) out vec2 v_uv;
layout(location = 1) flat out float v_much;
layout(location = 2) out float v_depth;
layout(location = 3) flat out int v_view;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const int i = gl_VertexIndex / 6;
    const vec2 corner = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1))[gl_VertexIndex % 6];
    const vec3 off = eye.xyz - at[i].xyz;
    const float far = max(length(off), 1e-3);
    // (x: to her left, as the game's space is the other way round)
    const vec3 to = off / far, x = normalize(cross(abs(to.y) > 0.99 ? vec3(1, 0, 0) : vec3(0, 1, 0), to)), y = cross(to, x);
    const float grown = clamp(far / 2.5, 1.0, 2.0); // (larger from afar, to be read there; it grows upwards, off what it names)
    const vec3 p = at[i].xyz + (x * corner.x * size[i].x + y * (corner.y + 1.0) * size[i].y) * grown;
    v_much = at[i].w * (1.0 - smoothstep(size[i].w * 0.8, size[i].w, far)) * smoothstep(0.2, 0.4, far);
    gl_Position = v_much > 0.004 ? view_proj[view] * vec4(p, 1.0) : vec4(0, 0, -1, 1);
    v_uv = vec2((0.5 - corner.x * 0.5) * size[i].z, (float(i) + 0.5 - corner.y * 0.5) / eye.w);
    v_depth = gl_Position.z, v_view = view;
}
