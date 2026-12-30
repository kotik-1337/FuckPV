// shaders/src/pre_visibility.glsl
// rr_pre_visibility — independent source-resolution visibility pre-pass
// (T-116/T-243): contrast + 5-tap unsharp presharpen at the internal RT
// resolution, executed before all post passes and before realistic OSD
// burn-in, independently of post_optics and the post pass mask.
// Compile-time variants select contrast only, presharp only, or both; no
// runtime branches. One quad, 2 triangles, attribute a_pos vec2 in [-1,1].
// Uniform budget: VS 0 vec4, FS 1 vec4 + 1 sampler. Varyings: 1.

attribute vec2 a_pos;

varying vec2 v_uv;

void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = a_pos * 0.5 + 0.5;
}

//#stage fragment
// ---------------------------------------------------------------------------

#ifdef MT_WEBGL
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
#endif

uniform sampler2D u_scene;
uniform vec4 u_vis;     // x: contrast strength, y: presharp strength, zw: 1/RT size

varying vec2 v_uv;

void main() {
    vec3 c0 = texture2D(u_scene, v_uv).rgb;

#ifdef RR_VIS_PRESHARP
    {
        vec2 tx = u_vis.zw;
        vec3 nb = texture2D(u_scene, v_uv + vec2(tx.x, 0.0)).rgb
                + texture2D(u_scene, v_uv - vec2(tx.x, 0.0)).rgb
                + texture2D(u_scene, v_uv + vec2(0.0, tx.y)).rgb
                + texture2D(u_scene, v_uv - vec2(0.0, tx.y)).rgb;
        c0 = c0 + (c0 - nb * 0.25) * (0.5 * u_vis.y);
    }
#endif
#ifdef RR_VIS_CONTRAST
    c0 = (c0 - 0.5) * (1.0 + 0.08 * u_vis.x) + 0.5;
#endif

    gl_FragColor = vec4(clamp(c0, 0.0, 1.0), 1.0);
}
