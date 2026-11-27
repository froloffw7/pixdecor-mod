#version 450

layout(set = 0, binding = 0) uniform sampler2D tex;

layout(push_constant, column_major) uniform PresentConstants {
    mat4 transform;
    vec2 uv_scale;
    vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
} data;

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;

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

void main() {
    vec4 color = texture(tex, uv);
    vec3 linear = srgb_to_linear(max(color.rgb, vec3(0.0)));
    out_color = vec4(
        linear * data.luminance_multiplier * data.alpha,
        color.a * data.alpha);
}
