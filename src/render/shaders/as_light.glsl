// Light in the colours the display is to have it in (tone.glsl), as bright as it was: what the particles' small picture keeps, toned as it goes over the frame.
vec3 as_light(vec3 x) {
    const vec3 y = vec3(0.299, 0.587, 0.114), seen = toned(x);
    return seen * (dot(x, y) / max(dot(seen, y), 1e-6));
}
