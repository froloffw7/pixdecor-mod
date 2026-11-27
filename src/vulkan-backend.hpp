#pragma once

#include <wayfire/scene-render.hpp>

#include <memory>
#include <optional>

#include "deco-backend.hpp"

namespace wf::pixdecor
{

/** Vulkan backend for GTK decoration compute and presentation. */
class vulkan_backend_t : public decoration_backend_t
{
  public:
    vulkan_backend_t();
    ~vulkan_backend_t() override;

    vulkan_backend_t(const vulkan_backend_t&) = delete;
    vulkan_backend_t& operator =(const vulkan_backend_t&) = delete;

    bool update_gtk(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale, bool active,
        double title_height, bool render_decorations) override;

    bool update_effects(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale, bool active,
        std::optional<wf::pointf_t> point, int title_height,
        int border_size, int shadow_size) override;

    void render(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& rectangle, float scale) override;

    void effect_changed() override;

  private:
    struct impl_t;
    std::unique_ptr<impl_t> impl;

    impl_t& ensure_impl();
};

} // namespace wf::pixdecor
