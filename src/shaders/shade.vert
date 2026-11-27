#version 450

layout(push_constant, column_major) uniform ShadeConstants {
    mat4 transform;
    vec2 uv_scale;
    vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
} data;

layout(constant_id = 1) const int TEXTURE_ROTATION = 0;

vec2 transform_texture_uv(vec2 uv, vec2 scale, vec2 offset) {
    if (TEXTURE_ROTATION == 1) {
        return vec2(1.0 - uv.y, uv.x) * scale + offset;
    } else if (TEXTURE_ROTATION == 2) {
        return vec2(1.0 - uv.x, 1.0 - uv.y) * scale + offset;
    } else if (TEXTURE_ROTATION == 3) {
        return vec2(uv.y, 1.0 - uv.x) * scale + offset;
    } else if (TEXTURE_ROTATION == 4) {
        return vec2(1.0 - uv.x, uv.y) * scale + offset;
    } else if (TEXTURE_ROTATION == 5) {
        return vec2(1.0 - uv.y, 1.0 - uv.x) * scale + offset;
    } else if (TEXTURE_ROTATION == 6) {
        return vec2(uv.x, 1.0 - uv.y) * scale + offset;
    } else if (TEXTURE_ROTATION == 7) {
        return vec2(uv.y, uv.x) * scale + offset;
    } else {
        return uv * scale + offset;
    }
}

layout(location = 0) out vec2 uv;

const vec2 positions[4] = vec2[4](
    vec2(0.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0),
    vec2(1.0, 0.0));

void main() {
    vec2 pos = positions[gl_VertexIndex];
    uv = transform_texture_uv(pos, data.uv_scale, data.uv_offset);
    gl_Position = data.transform * vec4(pos, 0.0, 1.0);
}
