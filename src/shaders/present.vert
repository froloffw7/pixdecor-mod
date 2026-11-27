#version 450

layout(push_constant, column_major) uniform PresentConstants {
    mat4 transform;
    vec2 uv_scale;
    vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
} data;

layout(location = 0) out vec2 uv;

const vec2 positions[4] = vec2[4](
    vec2(0.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0),
    vec2(1.0, 0.0));

void main() {
    vec2 pos = positions[gl_VertexIndex];
    uv = pos * data.uv_scale + data.uv_offset;
    gl_Position = data.transform * vec4(pos, 0.0, 1.0);
}
