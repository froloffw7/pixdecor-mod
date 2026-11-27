#ifndef MAX_SHADOWS
#define MAX_SHADOWS 4
#endif

struct DecorationParams {
    float titlebar_height;
    int width;
    int height;
    float scale;

    vec4 titlebar_border;
    vec4 titlebar_shadow;
    vec4 frame_border;
    vec4 frame_radius;
    vec4 titlebar_color;
    vec4 titlebar_border_color;
    vec4 titlebar_shadow_color;
    vec4 frame_border_color;
    vec4 margins;
    vec4 titlebar_grad_bottom;
    vec4 titlebar_grad_top;

    bool is_active;
};

struct ShadowSet {
    vec4 shadow_geom[MAX_SHADOWS];
    vec4 shadow_color[MAX_SHADOWS];
    uint count;
};

// Signed distance to a rounded rectangle. Coordinates use y-down and corner
// radii are ordered TL, TR, BR, BL.
float sd_rounded_rect(vec2 p, vec2 b, vec4 r) {
    float cr = (p.x < 0.0)
        ? ((p.y < 0.0) ? r.x : r.w)
        : ((p.y < 0.0) ? r.y : r.z);
    cr = min(cr, min(b.x, b.y));
    vec2 q = abs(p) - b + vec2(cr);
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - cr;
}

// Abramowitz-Stegun approximation used for the blurred shadow profile.
float erf(float x) {
    float s = sign(x);
    float ax = abs(x);
    float t = 1.0 / (1.0 + 0.3275911 * ax);
    float poly = (((((1.061405429 * t - 1.453152027) * t
                   + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t);
    float y = 1.0 - poly * exp(-ax * ax);
    return s * y;
}

// Porter-Duff source-over composition for straight-alpha colors.
vec4 over(vec4 src, vec4 dst) {
    float a = src.a + dst.a * (1.0 - src.a);
    vec3 rgb = (src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a)) / max(a, 1e-6);
    return vec4(rgb, a);
}

// Static 4x4 Bayer dithering. It keeps the average color unchanged between
// redraws while avoiding banding in the titlebar gradient.
float bayer4(vec2 p) {
    int x = int(mod(p.x, 4.0));
    int y = int(mod(p.y, 4.0));
    const float B[16] = float[16](
         0.0,  8.0,  2.0, 10.0,
        12.0,  4.0, 14.0,  6.0,
         3.0, 11.0,  1.0,  9.0,
        15.0,  7.0, 13.0,  5.0);
    return (B[y * 4 + x] + 0.5) / 16.0 - 0.5;
}

vec4 decorate_pixel(ivec2 pos, DecorationParams params, ShadowSet shadows) {
    if (pos.x >= params.width || pos.y >= params.height) {
        return vec4(0.0);
    }

    vec4 border = params.scale * params.frame_border;
    bool has_border = any(greaterThan(border, vec4(0.0)));
    vec4 radius = params.scale * params.frame_radius;

    int shadow_count = min(int(shadows.count), int(MAX_SHADOWS));

    // Margins are L, R, B, T, matching wf::decoration_margins_t.
    vec4 margins;
    if (shadow_count > 0) {
        margins = params.scale * params.margins;
    } else {
        margins = params.scale *
            vec4(params.frame_border.w, params.frame_border.yz, params.frame_border.x);
    }

    vec2 lo = vec2(margins.x, margins.w);
    vec2 hi = vec2(float(params.width), float(params.height)) - margins.yz;
    float decoration_top = lo.y;
    float px_u = 0.0;

    // Snap the client rectangle to the same integer texel boundary used by
    // the host layout. floor(x + 0.5) is part of the host/shader contract.
    vec2 lo_s = ceil(lo - vec2(0.5));
    vec2 hi_s = ceil(hi - vec2(0.5));
    vec2 ctr = (lo_s + hi_s) * 0.5;
    vec2 half_size = (hi_s - lo_s) * 0.5;

    vec2 bw = floor(vec2(border.w, border.x) + vec2(0.5));
    vec2 be = floor(vec2(border.y, border.z) + vec2(0.5));
    vec2 lo_outer = lo_s - bw;
    vec2 hi_outer = hi_s + be;
    vec2 ctr_outer = (lo_outer + hi_outer) * 0.5;
    vec2 half_outer = (hi_outer - lo_outer) * 0.5;
    vec2 rel_outer = vec2(pos) + 0.5 - ctr_outer;

    vec4 r_in_x = max(radius - vec4(bw.x, be.x, be.x, bw.x), vec4(0.0));
    vec4 r_in_y = max(radius - vec4(bw.y, bw.y, be.y, be.y), vec4(0.0));
    vec4 r_in = min(r_in_x, r_in_y);

    float d = sd_rounded_rect(vec2(pos) + 0.5 - ctr, half_size, r_in);
    float d_outer = has_border
        ? sd_rounded_rect(vec2(pos) + 0.5 - ctr_outer, half_outer, radius)
        : d;

    vec4 titlebar_color = vec4(0.0);
    if (params.titlebar_height > 0.0) {
        float tb_height = params.scale * params.titlebar_height;
        float tb_shadow_height = params.scale * params.titlebar_shadow.y;
        vec4 tb_border = params.scale * params.titlebar_border;

        float fx = float(pos.x) + 0.5;
        float fy = float(pos.y) + 0.5;
        float ext_s = ceil(lo.y + params.scale * params.titlebar_height - 0.5);

        // The titlebar is clipped to its own horizontal band.
        if (fx >= lo_s.x && fx < hi_s.x && fy >= lo_s.y && fy < ext_s + px_u) {
            float d_t = fy - lo_s.y;
            float d_b = ext_s - fy;
            float d_l = fx - lo_s.x;
            float d_r = hi_s.x - fx;

            float rows = ext_s - lo_s.y;
            float t = clamp((d_b - 0.5) / max(rows - 1.0, 1.0), 0.0, 1.0);
            vec4 grad = mix(params.titlebar_grad_bottom,
                            params.titlebar_grad_top, t);

            titlebar_color = over(grad, params.titlebar_color);
            titlebar_color.rgb += bayer4(vec2(pos)) * (1.0 / 255.0);

            vec4 hi_layer = vec4(
                mix(titlebar_color.rgb, params.titlebar_shadow_color.rgb,
                    params.titlebar_shadow_color.a),
                titlebar_color.a);

            float cov_h = clamp(tb_shadow_height + 0.5 - (d_t - tb_border.x), 0.0, 1.0);
            titlebar_color = mix(titlebar_color, hi_layer, cov_h);

            titlebar_color.a *= clamp(0.5 - d, 0.0, 1.0)
                              * clamp(0.5 + d_b, 0.0, 1.0);

            float cov_b = max(
                max(clamp(tb_border.x + 0.5 - d_t, 0.0, 1.0),
                    clamp(tb_border.y + 0.5 - d_r, 0.0, 1.0)),
                max(clamp(tb_border.z + 0.5 - d_b, 0.0, 1.0),
                    clamp(tb_border.w + 0.5 - d_l, 0.0, 1.0)));

            titlebar_color = mix(titlebar_color, params.titlebar_border_color, cov_b);
        }
    }

    vec4 outside = vec4(0.0);
    if (shadow_count > 0) {
        // CSS shadows are clipped to the outside of the border box.
        float clip_box = clamp(d_outer + px_u + 0.5, 0.0, 1.0);

        for (int i = 0; i < shadow_count; ++i) {
            vec4 g = shadows.shadow_geom[i] * params.scale;
            vec2 off = g.xy;
            float sigma = g.z;
            float spread = g.w;

            vec2 b_s = half_outer + spread;
            vec4 r_s = max(radius + spread, vec4(0.0));
            if (b_s.x <= 0.0 || b_s.y <= 0.0) {
                continue;
            }

            vec4 r_eff = sqrt(r_s * r_s + vec4(sigma * sigma));
            float ds = sd_rounded_rect(rel_outer - off, b_s, r_eff);

            float cov = (sigma > 0.0)
                ? 0.5 * (1.0 - erf(ds / (sigma * 1.41421356237)))
                : clamp(0.5 - ds, 0.0, 1.0);
            cov *= clip_box;

            outside = over(
                vec4(shadows.shadow_color[i].rgb, shadows.shadow_color[i].a * cov),
                outside);
        }
    }

    if (has_border) {
        float aa_in = clamp(d + px_u + 0.5, 0.0, 1.0);
        float aa_out = clamp(-d_outer + 0.5, 0.0, 1.0);
        float rc_b = aa_in * aa_out;

        vec4 border_layer = vec4(
            params.frame_border_color.rgb,
            params.frame_border_color.a * rc_b);
        outside = over(border_layer, outside);
    }

    vec4 result = over(titlebar_color, outside);
    return vec4(result.rgb * result.a, result.a);
}
