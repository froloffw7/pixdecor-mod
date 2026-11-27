static
const char* gtk_overlay =
    R"(
#version 320 es

precision highp float;
precision highp image2D;

// Adwaita — 2, "macOS-like" themes — 3–4
#define MAX_SHADOWS 4

layout(binding = 0, rgba32f) uniform writeonly image2D out_tex;
layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

// Window and element sizes
// ---- geometry: LOGICAL px (float, scale == 1) ----
layout(location = 1)  uniform float u_titlebar_height;   // 28 — from the theme (.csd .. -> min-height)
layout(location = 2)  uniform vec4  u_titlebar_border;   // Titlebar (T,R,B,L) titlebar borders: (0,0,1,0)
layout(location = 3)  uniform vec4  u_titlebar_shadow;   // inset 0 1px 0 0
layout(location = 4)  uniform vec4  u_frame_border;      // Window frame (T, R, B, L) - separate element
// buffer
layout(location = 5)  uniform int   u_width;             // width(int)
layout(location = 6)  uniform int   u_height;            // height(int)
// Frame radius around the window
layout(location = 7)  uniform vec4  u_frame_radius;      // Shadow (TL,TR,BR,BL) = (3,3,0,0)
// ---- palette (ARK Dark) ----
layout(location = 8)  uniform vec4  u_titlebar_color;      // #2f343f/#323843 — titlebar background color
layout(location = 9)  uniform vec4  u_titlebar_border_color; // #262a33/#262a33 — titlebar border color
layout(location = 10) uniform vec4  u_titlebar_shadow_color; // rgba(54,59,72,0.97) — shadow (inset stroke) color on the titlebar
layout(location = 11) uniform vec4  u_frame_border_color;  // rgba(0,0,0,0.0) transparent — window border color
// ---- Decoration geometry ----
// — static, client position in the buffer —
// (L, R, B, T) — like wf::decoration_margins_t
layout(location = 12) uniform vec4  u_margins;           // LOGICAL px (23,23,23+8,23-8)

// --- titlebar gradient: #262626 (bottom) -> #2b2b2b (top) ---
// set both to vec4(0) - if only u_titlebar_color is needed
layout(location = 13) uniform vec4  u_titlebar_grad_bottom;    // #262626
layout(location = 14) uniform vec4  u_titlebar_grad_top;       // #2b2b2b

// number of shadows
layout(location = 15) uniform int   u_shadow_count;
// ---- shadow: offset-x offset-y σ spread ----
// σ = ½·r·¾√2π
// box-shadow: 0 0 0 1px
// box-shadow: 0 8px 7.52(8px) 0 / box-shadow: 0 5px 4.7(5px) 0
// (offset_x, offset_y, σ, spread), px
layout(location = 16) uniform vec4 u_shadow_geom[MAX_SHADOWS];
// rgba(128,128,128,1.0)      | rgba(0,0,0,0.35)
// rgba(32,35,43,0.97)/rgba(32,35,43,0.87)
// ---- shadow: color (rgba) ----
layout(location = 20) uniform vec4 u_shadow_color[MAX_SHADOWS];

layout(location = 25) uniform float u_scale;

// ---- Helper functions ----

// Analytic signed distance function (SDF) for a rounded rectangle
// Coordinate system: x right, y DOWN, p — relative to the window center.
float sdRoundedRect(vec2 p, vec2 b, vec4 r) {
    float cr = (p.x < 0.0)
        ? ((p.y < 0.0) ? r.x : r.w)   // left half:  TL / BL
        : ((p.y < 0.0) ? r.y : r.z);  // right half: TR / BR
    cr = min(cr, min(b.x, b.y));      // radius no larger than half a side
    vec2 q = abs(p) - b + vec2(cr);
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - cr;
}

// SDF with ELLIPTICAL corners (rx, ry per corner TL,TR,BR,BL).
// rx==ry — bit-for-bit the old circle; zero semi-axis — miter.
float sdRoundedRectE(vec2 p, vec2 center, vec4 rx, vec4 ry) {
    vec2 r = vec2(
        (p.x < 0.0) ? ((p.y < 0.0) ? rx.x : rx.w) : ((p.y < 0.0) ? rx.y : rx.z),
        (p.x < 0.0) ? ((p.y < 0.0) ? ry.x : ry.w) : ((p.y < 0.0) ? ry.y : ry.z));

    r = min(r, center);
    // Zero semi-axis: the arc degenerates into a segment lying ON the edge line,
    // => true miter — a sharp corner of the FULL box. Zero BOTH semi-axes,
    // otherwise (rx>0, ry==0) shifts the corner inward by rx and cuts the edge.
    vec2 q = abs(p) - center;
    float corner;
    if (r.x > 0.0 && r.y > 0.0) {
      // pseudo-SDF: the 0-level is an exact ellipse
      q += r;
      vec2 w = max(q, vec2(0.0));
      corner = (length(w / r) - 1.0) * min(r.x, r.y);
    } else {
        // degenerate corner — miter, as before
        vec2 w = max(q, vec2(0.0));
        corner = length(w);
    }

    return min(max(q.x, q.y), 0.0) + corner;
}

// pick_corner_radius/sdRoundedRectCr: experimental variant against
// corner radius selection shifting due to offset. In practice it gives no
// visual improvement (verified), currently unused. Kept as
// groundwork in case this variant needs to be restored later.

// radius selection — by the UNSHIFTED point (true window geometry),
// apply the offset only to the distance itself, not to which corner we pick
float pick_corner_radius(vec2 rel, vec4 r) {
    return (rel.x < 0.0)
         ? ((rel.y < 0.0) ? r.x : r.w)
         : ((rel.y < 0.0) ? r.y : r.z);
}

float sdRoundedRectCr(vec2 p, vec2 b, float cr) {
    cr = min(cr, min(b.x, b.y));
    vec2 q = abs(p) - b + vec2(cr);
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - cr;
}

// erf (Abramowitz–Stegun 7.1.26) — for the blurred edge profile 0.5*erfc(d/(σ√2))
float erf(float x) {
    float s = sign(x), ax = abs(x);
    float t = 1.0 / (1.0 + 0.3275911 * ax);
    float y = 1.0 - (((((1.061405429 * t - 1.453152027) * t
             + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t)
             * exp(-ax * ax);
    return s * y;
}

// Portable Porter-Duff layer compositing function (Over)
vec4 over(vec4 src, vec4 dst) {
    float a = src.a + dst.a * (1.0 - src.a);
    vec3 rgb = (src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a)) / max(a, 1e-6);
    return vec4(rgb, a);
}

// ordered 4x4 dithering (Bayer): static between repaints,
// does not distort the average color
float bayer4(vec2 p) {
    int x = int(mod(p.x, 4.0)), y = int(mod(p.y, 4.0));
    const float B[16] = float[16](
         0.,  8.,  2., 10.,  12.,  4., 14.,  6.,
         3., 11.,  1.,  9.,  15.,  7., 13.,  5.);
    return (B[y * 4 + x] + 0.5) / 16.0 - 0.5;   // [-0.469 .. +0.469] LSB
}

// simple ordered dither (Bayer-like, without a pattern texture)
// for sub-pixel blur
float dither(ivec2 pos) {
    // hash → [0,1), deterministic per pixel coordinate
    float h = fract(sin(dot(vec2(pos), vec2(12.9898, 78.233))) * 43758.5453);
    return (h - 0.5) / 255.0;   // amplitude ±0.5 LSB per 8-bit channel
}

// select border width by side
float pick_border_width(vec2 rel, vec2 half_, vec4 w, float corner_r) {
    float dx = abs(rel.x) - half_.x;
    float dy = abs(rel.y) - half_.y;

    float w_horiz = rel.y < 0.0 ? w.x : w.z;   // top / bottom
    float w_vert  = rel.x < 0.0 ? w.w : w.y;   // left / right

    if (corner_r <= 0.0) {
        // sharp corner — true miter, the jump is geometrically correct
        return (dx > dy) ? w_vert : w_horiz;
    }

    // rounded corner — blend smoothly in a ~radius band around the diagonal
    float t = smoothstep(-corner_r, corner_r, dx - dy);
    return mix(w_horiz, w_vert, t);
}

void main() {
    ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
    if (pos.x >= u_width || pos.y >= u_height) return;

    vec4  border = u_scale * u_frame_border; // Frame border size
    bool  has_border = any(greaterThan(border, vec4(0.0)));
    vec4  radius = u_scale * u_frame_radius; // Frame border radius

    int shadow_count = u_shadow_count;
    if (shadow_count > MAX_SHADOWS) shadow_count = MAX_SHADOWS;

    // — static, client position in the buffer —
    // (L, R, B, T) — like wf::decoration_margins_t
    vec4 margins;
    if (u_shadow_count > 0) {
        margins = u_scale * u_margins;
    } else //  (T, R, B, L)  ==> (L, R, B, T)
        margins = u_scale * vec4(u_frame_border.w, vec2(u_frame_border.yz), u_frame_border.x);
    // ---- ROUNDING CONTRACT (layout) ----
    // Physical rectangle = floor(logical * scale + 0.5): float32,
    // OPERATION ORDER as here. The host places the client surface
    // using the SAME formula and the same values.
    // Forbidden: round() — ties are implementation-defined; lround/nearbyint —
    // half-even; floorf on the host must be with +0.5f, not roundf.
    // margins = floor(margins + vec4(0.5));
    // (L, R, B, T) — like wf::decoration_margins_t
    vec2 lo = vec2(margins.x, margins.w);                         // (L, T)
    vec2 hi = vec2(float(u_width), float(u_height)) - margins.yz; // (R, B)
    float decoration_top = lo.y; // top of the titlebar
    float px_u = 0.0;                                 // physical px of slack

    // --- SNAP the titlebar strip: match the rasterized client boundary ---
    vec2 lo_s  = ceil(lo - vec2(0.5));        // (L, T) — first texel inside
    vec2 hi_s  = ceil(hi - vec2(0.5));        // (R, B) — first texel outside
    vec2  ctr   = (lo_s + hi_s) * 0.5;
    vec2  half_ = (hi_s - lo_s) * 0.5;
    // --- snap the border: integer thicknesses in texels ---
    vec2  bw = floor(vec2(border.w, border.x) + vec2(0.5));  // (L, T)
    vec2  be = floor(vec2(border.y, border.z) + vec2(0.5));  // (R, B)
    vec2  lo_outer = lo_s - bw;
    vec2  hi_outer = hi_s + be;
    // OUTER SDF: snapped box, full radius
    vec2  ctr_outer  = (lo_outer + hi_outer) * 0.5;
    vec2  half_outer = (hi_outer - lo_outer) * 0.5;
    vec2  rel_outer  = vec2(pos) + 0.5 - ctr_outer;

    // CONTENT SDF: snapped box, radii — from the snapped widths (see below)
    // Mask SDF: straight edges hard, corner arcs soft
    vec4  r_in_x = max(radius - vec4(bw.x, be.x, be.x, bw.x), vec4(0.0)); // TL,TR,BR,BL − (L,R,R,L)
    vec4  r_in_y = max(radius - vec4(bw.y, bw.y, be.y, be.y), vec4(0.0)); // (T,T,B,B)
#if 1
    vec4  r_in = min(r_in_x, r_in_y);
    float d = sdRoundedRect(vec2(pos) + 0.5 - ctr, half_, r_in);
    float d_outer = has_border
        ? sdRoundedRect(vec2(pos) + 0.5 - ctr_outer, half_outer, radius)
        : d;
#else
    // Ellipse approximation
    float d = sdRoundedRectE(vec2(pos) + 0.5 - ctr, half_, r_in_x, r_in_y);
    float d_outer = has_border
        ? sdRoundedRectE(vec2(pos) + 0.5 - ctr_outer, half_outer, radius, radius)
        : d;
#endif
    vec4 titlebar_color = vec4(0.0);
    if (u_titlebar_height > 0.0) {
        float tb_height        = u_scale * u_titlebar_height;
        float tb_shadow_height = u_scale * u_titlebar_shadow.y;
        vec4  tb_border        = u_scale * u_titlebar_border;

        float extent_top = decoration_top + tb_height;
        float fx = float(pos.x) + 0.5;
        float fy = float(pos.y) + 0.5;

        // --- titlebar: ONLY in its own strip, otherwise we'll paint over the client ---
        // --- SNAP the titlebar strip: match the rasterized client boundary ---
        float ext_s = ceil(lo.y + u_scale * u_titlebar_height - 0.5);  // snap the FINAL position

        // --- titlebar: ONLY in its own strip, otherwise we'll paint over the client ---
        if (fx >= lo_s.x && fx < hi_s.x && fy >= lo_s.y && fy < ext_s + px_u) {
            // inner lines — from the snapped edges
            float d_t = fy - lo_s.y;    float d_b = ext_s - fy;
            float d_l = fx - lo_s.x;    float d_r = hi_s.x - fx;

            // --- GRADIENT = base fill of the strip ---
            float rows = ext_s - lo_s.y;  // integer: ceil − ceil
            float t    = clamp((d_b - 0.5) / max(rows - 1.0, 1.0), 0.0, 1.0);
            // t=1 on the top row of the strip, t=0 on the bottom (endpoint-exact)
            vec4 grad = mix(u_titlebar_grad_bottom,   // #262626 — bottom (at the client)
                            u_titlebar_grad_top,      // #2b2b2b — top (at the border)
                            t);
            // background: image OVER background-color
            titlebar_color = over(grad, u_titlebar_color);
            // ±0.5 LSB of the final color, RGB only
            titlebar_color.rgb += bayer4(vec2(pos)) * (1.0 / 255.0);
            // shadow — from the LOCAL gradient color
            // Blend with the result of the previous stage (was u_titlebar_color)!
            vec4 hi_layer = vec4(
                mix(titlebar_color.rgb, u_titlebar_shadow_color.rgb,
                                        u_titlebar_shadow_color.a), titlebar_color.a);
            // Substruct titlebar border top from dt_t
            float cov_h = clamp(tb_shadow_height + 0.5 - (d_t - tb_border.x), 0.0, 1.0);
            titlebar_color = mix(titlebar_color, hi_layer, cov_h);
            // (TL,TR,BR,BL)  (T,R,B,L)
            /* if (radius.x > (border.x + border.w) || radius.y > (border.x + border.y)) { */
                // AA of rounded corners
                titlebar_color.a *= clamp(0.5 -   d, 0.0, 1.0)   // left/right/top + corners
                                 *  clamp(0.5 + d_b, 0.0, 1.0);  // bottom (aa_b)
            /*} else {
                // AA of square corners
                float aa_l = clamp(fx - lo.x           + 0.5, 0.0, 1.0); // d = lo.x − fx -> 0.5 − d = fx − lo.x + 0.5
                float aa_r = clamp(hi.x - fx           + 0.5, 0.0, 1.0); // ← hi.x − fx, NOT fx − hi.x
                float aa_t = clamp(fy - decoration_top + 0.5, 0.0, 1.0); // d = dt − fy
                float aa_b = clamp(extent_top - fy     + 0.5, 0.0, 1.0);
                titlebar_color.a *= aa_l * aa_r * aa_t * aa_b;
            }*/
            // Titlebar border on top of everything
            float cov_b = max(
                max(clamp(tb_border.x + 0.5 - d_t, 0.0, 1.0),
                    clamp(tb_border.y + 0.5 - d_r, 0.0, 1.0)),
                max(clamp(tb_border.z + 0.5 - d_b, 0.0, 1.0),
                    clamp(tb_border.w + 0.5 - d_l, 0.0, 1.0)));

            titlebar_color = mix(titlebar_color, u_titlebar_border_color, cov_b);
        }
    }
    vec4 outside = vec4(0.0);
    if (u_shadow_count > 0) {
        // CSS: the shadow is not drawn inside the border-box — common clip for all layers
        float clip_box = clamp(d_outer + px_u + 0.5, 0.0, 1.0);

        for (int i = 0; i < shadow_count; i++) {
            vec4  g     = u_shadow_geom[i] * u_scale;
            vec2  off   = g.xy;
            float sigma = g.z;
            float s     = g.w; // spread, allow < 0
            // shadow shape: border-box expanded by spread (radii grow by s)
            vec2 b_s = half_outer + s;
            vec4 r_s = max(radius + s, vec4(0.0));
            if (b_s.x <= 0.0 || b_s.y <= 0.0) continue; // degenerate negative spread

            vec4  r_eff = sqrt(r_s * r_s + vec4(sigma * sigma));  // σ=0 → r+s, suitable for a ring
            float ds    = sdRoundedRect(rel_outer - off, b_s, r_eff);

            float cov = (sigma > 0.0)
                ? 0.5 * (1.0 - erf(ds / (sigma * 1.41421356237)))
                : clamp(0.5 - ds, 0.0, 1.0);                 // ring: hard edge with AA
            cov *= clip_box;
            // first in the list — on top
            outside = over(vec4(u_shadow_color[i].rgb, u_shadow_color[i].a * cov), outside);
        }
    }
    // --- border: strip EXACTLY between the content (d=0) and the outer contour (d_outer=0) ---
    if (has_border) {
        float aa_in  = clamp(d + px_u + 0.5, 0.0, 1.0);   // ramps up coming out of the content
        float aa_out = clamp(-d_outer + 0.5, 0.0, 1.0);   // ramps down before the outer contour
        float rc_b   = aa_in * aa_out;

        vec4 border_layer = vec4(u_frame_border_color.rgb, u_frame_border_color.a * rc_b);
        outside = over(border_layer, outside);
    }

    vec4 outc = over(titlebar_color, outside);

    imageStore(out_tex, pos, vec4(outc.rgb * outc.a, outc.a));
}
)";
