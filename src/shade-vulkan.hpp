#pragma once

#include <wayfire/scene-render.hpp>

#include <memory>

namespace wf::pixdecor
{

enum class shade_render_result_t
{
    rendered,
    fallback_required,
    inactive,
};

/** Render the two shade passes with a Vulkan graphics pipeline. */
shade_render_result_t render_shade_vulkan(const wf::scene::render_instruction_t& data,
    const std::shared_ptr<wf::texture_t>& texture,
    const wf::geometry_t& body_destination, const wf::regionf_t& body_damage,
    const wf::geometry_t& full_destination, const wf::regionf_t& titlebar_damage);

} // namespace wf::pixdecor
