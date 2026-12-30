// What is drawn small (smoke, fog, flames), laid over the picture: for temporal_added.glsl and particles_under.frag (LAY). Whoever takes it has u_added, u_color, v_layer, and `part` and `added` among its
// numbers; OWN_DEPTHS: u_depths, too.
// Smoke over the picture. It is kept as light, the picture is toned (SmoothingOptions::mixed).
vec3 through(vec3 c, vec4 s) {
    const vec4 o = over_toned(c, s, added.z > 0.5);
    return c * (1.0 - o.a) + o.rgb;
}
// What the small picture has here. Its texels each belong to the depth the frame has at their middle: at an edge only those count that lie as deep as this
// pixel, or the smoke behind a thing went over its edge, and the thing's shape into the smoke, in steps as large as those texels.
vec4 added_at(highp vec2 at, highp float own) {
    const highp vec2 size_ = vec2(textureSize(u_added, 0).xy), p = at * added.xy * size_;
    const vec4 plain = textureLod(u_added, vec3(p / size_, float(v_layer)), 0.0);
    if (max(plain.a, max(plain.r, max(plain.g, plain.b))) <= 0.0002) return vec4(0.0);
    const highp vec2 used = max(floor(added.xy * size_ + 0.5), 1.0), to_frame = (part.zw - part.xy + 1.0) / used;
    const ivec2 low = ivec2(floor(p - 0.5)), most = ivec2(used) - 1;
    const vec2 f = p - 0.5 - vec2(low);
    vec4 depths;
#ifdef OWN_DEPTHS
    if (added.w > 0.5) { // (all four in one look)
        if (any(lessThan(low, ivec2(0))) || any(greaterThanEqual(low, most))) return plain; // (the picture's rim)
        depths = textureGather(u_depths, vec3((vec2(low) + 1.0) / size_, float(v_layer)), 0).wzxy;
    } else
#endif
    for (int k = 0; k < 4; k++) depths[k] = texelFetch(u_color, ivec3(ivec2(part.xy + (vec2(clamp(low + ivec2(k & 1, k >> 1), ivec2(0), most)) + 0.5) * to_frame), v_layer), 0).a;
    const vec4 off = abs(depths - own) / max(max(depths, vec4(own)), vec4(1e-6));
    if (all(lessThan(off, vec4(0.08)))) return plain;
    vec4 w = vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y) + 0.02;
    w *= 1.0 - smoothstep(0.08, 0.2, off) * 0.999;
    vec4 sum = vec4(0.0);
    for (int k = 0; k < 4; k++) sum += texelFetch(u_added, ivec3(clamp(low + ivec2(k & 1, k >> 1), ivec2(0), most), v_layer), 0) * w[k];
    return sum / dot(w, vec4(1.0));
}
