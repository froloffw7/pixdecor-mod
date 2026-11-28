#include "shade-gles.hpp"

#include <wayfire/opengl.hpp>

#include <glm/glm.hpp>

namespace wf::pixdecor
{

namespace
{

gl_geometry to_gl_geometry(const wf::geometry_t& geometry)
{
    return {
        .x1 = float(geometry.x),
        .y1 = float(geometry.y),
        .x2 = float(geometry.x + geometry.width),
        .y2 = float(geometry.y + geometry.height),
    };
}

} // namespace

void render_shade_gles(const wf::scene::render_instruction_t& data,
    const std::shared_ptr<wf::texture_t>& texture,
    const wf::geometry_t& body_destination, const wf::regionf_t& body_damage,
    const wf::geometry_t& full_destination, const wf::regionf_t& titlebar_damage)
{
    if (!texture)
    {
        return;
    }

    const auto body_box = to_gl_geometry(body_destination);
    const auto full_box = to_gl_geometry(full_destination);

    wf::gles::run_in_context([&]
    {
        wf::gles::bind_render_buffer(data.target);

        if (!body_damage.empty())
        {
            data.pass->custom_gles_subpass(data.target, [&]
            {
                wf::gles::for_each_scissor_rect(data.target, body_damage, [&]
                {
                    OpenGL::render_transformed_texture(wf::gles_texture_t{texture},
                        body_box, {}, wf::gles::render_target_orthographic_projection(data.target),
                        glm::vec4(1.0f), 0);
                });
            });
        }

        if (!titlebar_damage.empty())
        {
            data.pass->custom_gles_subpass(data.target, [&]
            {
                wf::gles::for_each_scissor_rect(data.target, titlebar_damage, [&]
                {
                    OpenGL::render_transformed_texture(wf::gles_texture_t{texture},
                        full_box, {}, wf::gles::render_target_orthographic_projection(data.target),
                        glm::vec4(1.0f), 0);
                });
            });
        }
    });
}

} // namespace wf::pixdecor
