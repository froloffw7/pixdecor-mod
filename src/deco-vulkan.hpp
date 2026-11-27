#pragma once

#include <wayfire/scene-render.hpp>

#include <memory>

namespace wf::pixdecor
{

/** Vulkan compute backend for the GTK decoration shader. */
class vulkan_backend_t
{
  public:
    vulkan_backend_t();
    ~vulkan_backend_t();

    vulkan_backend_t(const vulkan_backend_t&) = delete;
    vulkan_backend_t& operator =(const vulkan_backend_t&) = delete;

    bool update(const wf::geometry_t& rectangle, float scale, bool active,
        double title_height, bool render_decorations);

    bool render(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle);

  private:
    struct impl_t;
    std::unique_ptr<impl_t> impl;
};

} // namespace wf::pixdecor
