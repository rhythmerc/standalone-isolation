// The contact shade (contact.frag) at a place of the part of the frame that was drawn, in its pixels: for temporal.frag, or particles_under.frag (LAY) where that comes first. Whoever takes it has u_contact and v_layer.
// `which`: 1 and up: the pixel of a texel's four that was looked at (contact.frag).
// What it multiplies is in the display's space without its root taken. What glows gives its light whatever stands beside it.
mediump float contact_at(highp vec2 p, mediump float bright, highp float which) {
    const highp vec2 off = vec2(mod(which - 1.0, 2.0), floor((which - 1.0) * 0.5));
    const mediump float open = textureLod(u_contact, vec3(((p - off) * 0.5 + 0.25) / vec2(textureSize(u_contact, 0).xy), float(v_layer)), 0.0).r;
    return mix(open, 1.0, smoothstep(0.85, 1.05, bright));
}
