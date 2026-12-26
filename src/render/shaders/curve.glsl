// The game's curve (render/grade.h) and the way back, on the brightness: what is kept as light goes over a picture that is toned already.
const vec3 BRIGHT = vec3(0.299, 0.587, 0.114);
float curve(float x) { return x < 0.25 ? 0.232727 * x / (0.25 - 0.2 * x) : 0.709091 * (x - 0.25) / (0.95 * x + 0.25) + 0.290909; }
float light_of(float y) {
    const float t = min((y - 0.290909) * 1.410256, 1.0);
    return y < 0.290909 ? y * 0.25 / (0.232727 + 0.2 * y) : (0.25 + 0.25 * t) / (1.0 - 0.95 * t);
}
// How bright what the frame has there is, as light: `y` is its brightness. What glows past white keeps by how much (BEYOND, tone.glsl).
float light_behind(vec3 c, float y) {
    const float most = max(c.r, max(c.g, c.b));
    const float dim = light_of(min(y, 0.947)), past = (most - 1.0) * (1.0 / 0.06);
    // (Over from the one to the other little by little: a deep red whose red is just full is far from white, and lay in hard patches where the smoothing put it now under 1, now over.)
    return past > 0.0 ? mix(dim, 4.0 * exp2(min(past, 6.0)), smoothstep(0.0, 0.5, past)) : dim;
}
