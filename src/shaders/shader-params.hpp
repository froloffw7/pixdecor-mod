#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace wf::pixdecor::vk
{

constexpr uint32_t max_shadows = 4;
constexpr uint32_t shadow_set_count = 2;

/**
 * Parameters stored in Vulkan push constants.
 *
 * Keep this layout in sync with DecorationParams in decoration.glsl. The
 * uint32_t is the shader's bool is_active; using uint32_t avoids depending on
 * the C++ representation of bool in a GPU-facing structure.
 */
struct alignas(16) ShaderParams
{
    float titlebar_height;
    int32_t width;
    int32_t height;
    float scale;

    glm::vec4 titlebar_border;
    glm::vec4 titlebar_shadow;
    glm::vec4 frame_border;
    glm::vec4 frame_radius;
    glm::vec4 titlebar_color;
    glm::vec4 titlebar_border_color;
    glm::vec4 titlebar_shadow_color;
    glm::vec4 frame_border_color;
    glm::vec4 margins;
    glm::vec4 titlebar_grad_bottom;
    glm::vec4 titlebar_grad_top;

    uint32_t is_active;
};

struct alignas(16) ShadowSet
{
    glm::vec4 shadow_geom[max_shadows];
    glm::vec4 shadow_color[max_shadows];
    uint32_t count;
};

/** Both active and backdrop box-shadow variants. */
struct ShadowBuffer
{
    ShadowSet sets[shadow_set_count];
};

struct alignas(16) PresentParams
{
    glm::mat4 transform;
    glm::vec2 uv_scale;
    glm::vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
};

struct alignas(16) ShadeParams
{
    glm::mat4 transform;
    glm::vec2 uv_scale;
    glm::vec2 uv_offset;
    float alpha;
    float luminance_multiplier;
};

static_assert(sizeof(ShaderParams) == 208, "Unexpected Vulkan push-constant layout");
static_assert(sizeof(ShadowSet) == 144, "Unexpected Vulkan shadow-set layout");
static_assert(sizeof(ShadowBuffer) == 288, "Unexpected Vulkan storage-buffer layout");
static_assert(sizeof(PresentParams) == 96, "Unexpected Vulkan presentation layout");
static_assert(sizeof(ShadeParams) == 96, "Unexpected Vulkan shade layout");

} // namespace wf::pixdecor::vk
