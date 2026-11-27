#include "shade-vulkan.hpp"
#include "shaders/shader-params.hpp"
#include "shade.vert.h"
#include "shade.frag.h"

#include <wayfire/debug.hpp>
#include <wayfire/vulkan.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdint>

namespace wf::pixdecor
{

namespace
{

namespace pvk = wf::pixdecor::vk;

class shade_vulkan_state_t : public wf::custom_data_t
{
  public:
    std::shared_ptr<wf::vk::graphics_pipeline_t> pipeline;
};

shade_vulkan_state_t* ensure_shade_vulkan(wf::vulkan_render_state_t& state)
{
    if (auto data = state.get_data<shade_vulkan_state_t>())
    {
        return data.get();
    }

    auto context = state.get_context();
    auto vertex_shader = context->load_shader_module(
        shade_vert_data, sizeof(shade_vert_data));
    auto fragment_shader = context->load_shader_module(
        shade_frag_data, sizeof(shade_frag_data));
    if ((vertex_shader == VK_NULL_HANDLE) || (fragment_shader == VK_NULL_HANDLE))
    {
        if (vertex_shader != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(context->get_device(), vertex_shader, nullptr);
        }
        if (fragment_shader != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(context->get_device(), fragment_shader, nullptr);
        }
        return nullptr;
    }

    wf::vk::pipeline_params_t params;
    params.shaders = {
        {VK_SHADER_STAGE_VERTEX_BIT, vertex_shader},
        {VK_SHADER_STAGE_FRAGMENT_BIT, fragment_shader},
    };
    params.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    params.descriptor_set_layouts = {
        wf::vk::pipeline_params_t::texture_descriptor_set_t{}
    };
    params.push_constants = {
        VkPushConstantRange{
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0, sizeof(pvk::ShadeParams)
        }
    };

    auto data = std::make_unique<shade_vulkan_state_t>();
    data->pipeline = std::make_shared<wf::vk::graphics_pipeline_t>(context, params);
    auto ptr = data.get();
    state.store_data<shade_vulkan_state_t>(std::move(data));
    return ptr;
}

} // namespace

shade_render_result_t render_shade_vulkan(const wf::scene::render_instruction_t& data,
    const std::shared_ptr<wf::texture_t>& texture,
    const wf::geometry_t& body_destination, const wf::regionf_t& body_damage,
    const wf::geometry_t& full_destination, const wf::regionf_t& titlebar_damage)
{
    if (!texture)
    {
        return shade_render_result_t::fallback_required;
    }

    texture->set_filter_mode(WLR_SCALE_FILTER_BILINEAR);

    bool pipeline_ready = false;
    const bool rendered = data.pass->custom_vulkan_subpass(
        [&](wf::vulkan_render_state_t& state, wf::vk::command_buffer_t& command_buffer)
    {
        auto* vk_state = ensure_shade_vulkan(state);
        if (!vk_state || !vk_state->pipeline)
        {
            return;
        }

        auto descriptor_set = state.get_descriptor_pool()->get_descriptor_set(
            command_buffer, texture);
        if (descriptor_set == VK_NULL_HANDLE)
        {
            return;
        }

        wf::vk::texture_sampling_params_t sampling{texture};
        wf::vk::pipeline_specialization_t specialization;
        specialization.add_specialization_for_texture(texture);
        specialization.add_specialization(2, 2 * sizeof(uint32_t),
            static_cast<uint32_t>(texture->get_color_transform().primaries));

        auto [layout, pipeline] = command_buffer.bind_pipeline(
            vk_state->pipeline, data.target, specialization);
        if ((layout == VK_NULL_HANDLE) || (pipeline == VK_NULL_HANDLE))
        {
            return;
        }

        pipeline_ready = true;
        command_buffer.set_full_viewport(data.target);
        command_buffer.bind_texture(texture);
        vkCmdBindDescriptorSets(command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            layout, 0, 1, &descriptor_set, 0, nullptr);

        const auto luminance_multiplier = wf::compute_luminance_multiplier(
            texture->get_color_transform().transfer_function,
            data.target.get_output_transfer_function());

        auto draw_quad = [&](const wf::geometry_t& destination,
            const wf::regionf_t& damage)
        {
            if ((destination.width <= 0.0) || (destination.height <= 0.0) ||
                damage.empty())
            {
                return;
            }

            pvk::ShadeParams params{};
            const glm::mat4 scale = glm::scale(glm::mat4(1.0f),
                glm::vec3(float(destination.width), -float(destination.height), 1.0f));
            const glm::mat4 translate = glm::translate(glm::mat4(1.0f),
                glm::vec3(float(destination.x),
                    float(destination.y + destination.height), 0.0f));
            params.transform = wf::vk::render_target_transform(data.target) *
                translate * scale;
            params.uv_scale = sampling.get_uv_scale();
            params.uv_offset = sampling.get_uv_offset();
            params.alpha = 1.0f;
            params.luminance_multiplier = luminance_multiplier;

            vkCmdPushConstants(command_buffer, layout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(params), &params);

            command_buffer.for_each_scissor_rect(data.target,
                damage & data.target.geometry, [&]
            {
                vkCmdDraw(command_buffer, 4, 1, 0, 0);
            });
        };

        draw_quad(body_destination, body_damage);
        draw_quad(full_destination, titlebar_damage);
    });

    if (!rendered)
    {
        return shade_render_result_t::inactive;
    }
    return pipeline_ready
        ? shade_render_result_t::rendered
        : shade_render_result_t::fallback_required;
}

} // namespace wf::pixdecor
