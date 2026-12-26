// Light in the colours the display is to have it in (tone.glsl), as bright as it was: what the particles' small picture keeps, toned as it goes over the frame.
// The table's first steps are too coarse to tell a hue by: of next to no light only one colour would be left, red or blue rims about all smoke. That keeps its own.
vec3 as_light(vec3 x) {
    const vec3 y = vec3(0.299, 0.587, 0.114), seen = toned(x);
    const float much = dot(seen, y);
    return mix(min(x, vec3(500.0)), seen * min(dot(x, y) / max(much, 1e-6), 500.0), smoothstep(5e-5, 1e-3, much)); // (500: many lie over each other, and the picture holds 65504)
}
