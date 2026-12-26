// The game's curve (render/grade.h) and the way back, on the brightness: what is kept as light goes over a picture that is toned already.
const mediump vec3 BRIGHT = vec3(0.299, 0.587, 0.114);
mediump float curve(mediump float x) { return x < 0.25 ? 0.232727 * x / (0.25 - 0.2 * x) : 0.709091 * (x - 0.25) / (0.95 * x + 0.25) + 0.290909; }
mediump float light_of(mediump float y) {
    const mediump float t = min((y - 0.290909) * 1.410256, 1.0);
    return y < 0.290909 ? y * 0.25 / (0.232727 + 0.2 * y) : (0.25 + 0.25 * t) / (1.0 - 0.95 * t);
}
// How bright what the frame has there is, as light: `y` is its brightness. What glows past white keeps by how much (BEYOND, tone.glsl).
mediump float light_behind(mediump vec3 c, mediump float y) {
    const mediump float most = max(c.r, max(c.g, c.b));
    return most > 1.0 ? 4.0 * exp2(min((most - 1.0) * (1.0 / 0.06), 6.0)) : light_of(min(y, 0.947));
}
