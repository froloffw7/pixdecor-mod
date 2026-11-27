#pragma once

#include <wayfire/scene-render.hpp>

#include <optional>

namespace wf::pixdecor
{

/** Common interface for GLES and Vulkan decoration backends. */
class decoration_backend_t
{
  public:
    virtual ~decoration_backend_t() = default;

    virtual bool update_gtk(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale, bool active,
        double title_height, bool render_decorations) = 0;

    virtual bool update_effects(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale, bool active,
        std::optional<wf::pointf_t> point, int title_height,
        int border_size, int shadow_size) = 0;

    virtual void render(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale) = 0;

    virtual void effect_changed() = 0;
};

} // namespace wf::pixdecor
