// Light, times the exposure, as the display is to have it (render/grade.h): one look into a small table.
mediump vec3 toned(mediump vec3 x) {
    x = min(x, vec3(20.0));
    const mediump vec3 s = textureLod(t_grade, sqrt(x / (x + 1.0)) * (31.0 / 32.0 / 0.9759001) + 0.5 / 32.0, 0.0).rgb;
    return s * s;
}
