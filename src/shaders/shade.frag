#version 450

layout(set = 0, binding = 0) uniform sampler2D tex;

layout(push_constant, column_major) uniform ShadeConstants {
    mat4 transform;
    vec2 uv_scale;
    vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
} data;

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;

layout(constant_id = 0) const int TEXTURE_TRANSFORM = 0;
layout(constant_id = 2) const int SOURCE_PRIMARIES = 1;

#define TRANSFER_SRGB 1
#define TRANSFER_PQ 2
#define TRANSFER_LINEAR 4
#define TRANSFER_GAMMA22 8
#define TRANSFER_BT1886 16

#define PRIMARIES_SRGB 1
#define PRIMARIES_BT2020 2

float srgb_channel_to_linear(float x) {
    return mix(x / 12.92,
        pow((x + 0.055) / 1.055, 2.4),
        x > 0.04045);
}

vec3 srgb_to_linear(vec3 color) {
    return vec3(
        srgb_channel_to_linear(color.r),
        srgb_channel_to_linear(color.g),
        srgb_channel_to_linear(color.b));
}

vec3 pq_to_linear(vec3 color) {
    const float inv_m1 = 1.0 / 0.1593017578125;
    const float inv_m2 = 1.0 / 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.687562;
    vec3 num = max(pow(color, vec3(inv_m2)) - c1, vec3(0.0));
    vec3 denom = c2 - c3 * pow(color, vec3(inv_m2));
    return pow(num / denom, vec3(inv_m1));
}

vec3 bt1886_to_linear(vec3 color) {
    const float lmin = 0.01;
    const float lmax = 100.0;
    const float lb = pow(lmin, 1.0 / 2.4);
    const float lw = pow(lmax, 1.0 / 2.4);
    const float a = pow(lw / lb, 2.4);
    const float b = lb / (1.0 + lb);
    return a * pow(max(color + b, vec3(0.0)), vec3(2.4)) - lmin;
}

vec3 bt2020_to_srgb(vec3 color) {
    return vec3(
         1.660491467 * color.r - 0.587641418 * color.g - 0.07284992933 * color.b,
        -0.1245504916 * color.r + 1.132900119 * color.g - 0.008349377662 * color.b,
        -0.01815076917 * color.r - 0.100578852 * color.g + 1.118729472 * color.b);
}

void main() {
    vec4 sampled = textureLod(tex, uv, 0.0);
    float alpha = sampled.a;
    vec3 rgb = alpha > 0.0 ? sampled.rgb / alpha : vec3(0.0);

    if (TEXTURE_TRANSFORM != TRANSFER_LINEAR) {
        rgb = max(rgb, vec3(0.0));
    }
    if (TEXTURE_TRANSFORM == TRANSFER_SRGB) {
        rgb = srgb_to_linear(rgb);
    } else if (TEXTURE_TRANSFORM == TRANSFER_PQ) {
        rgb = pq_to_linear(rgb);
    } else if (TEXTURE_TRANSFORM == TRANSFER_GAMMA22) {
        rgb = pow(rgb, vec3(2.2));
    } else if (TEXTURE_TRANSFORM == TRANSFER_BT1886) {
        rgb = bt1886_to_linear(rgb);
    }

    rgb *= data.luminance_multiplier;
    if (SOURCE_PRIMARIES == PRIMARIES_BT2020) {
        rgb = bt2020_to_srgb(rgb);
    }

    out_color = vec4(rgb * alpha, alpha) * data.alpha;
}
