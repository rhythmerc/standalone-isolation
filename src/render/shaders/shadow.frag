#version 450
// A lamp's map keeps depths alone. CUTOUT: but for the holes (a grate's), by level.frag's rule without its noises.
#ifdef CUTOUT
layout(location = 0) in vec3 v_uv;
layout(set = 2, binding = 0) uniform sampler2D t_diffuse;
layout(set = 2, binding = 1) uniform sampler2D t_alpha;
layout(set = 3, binding = 0) uniform Cut { vec4 scales; uvec4 how; }; // the UV scales of the two, the opacity; 1: the second says, 2: by its red
#endif
void main() {
#ifdef CUTOUT
    const vec4 a = texture(t_alpha, v_uv.xy * scales.y);
    const float alpha = how.x == 0u ? texture(t_diffuse, v_uv.xy * scales.x).a : how.x == 2u ? a.r : a.a;
    if (alpha * scales.z * v_uv.z < 0.5) discard;
#endif
}
