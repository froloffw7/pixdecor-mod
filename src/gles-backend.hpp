#pragma once

#include <wayfire/opengl.hpp>
#include <GLES3/gl32.h>
#include <wayfire/scene-render.hpp>

#include "deco-backend.hpp"

namespace wf::pixdecor
{

class gles_backend_t : public decoration_backend_t
{
    /** Background effects. */
    GLuint motion_program,
           diffuse1_program,
           diffuse2_program,
           project1_program,
           project2_program,
           project3_program,
           project4_program,
           project5_program,
           project6_program,
           advect1_program,
           advect2_program,
           render_program,
           render_overlay_program;

    GLuint texture,
           b0u, b0v, b0d, b1u, b1v, b1d,
           neural_network_texture;

    int px_width;
    int px_height;

    bool texture_valid = false;

    void create_programs();
    void destroy_programs();

    void create_textures();
    void destroy_textures();

    void dispatch_region(const wf::region_t& region);

    void render_region(GLuint program, const wf::region_t& region,
        const wf::dimensions_t& size);

    void recreate_textures();

    void upload_box_shadow_static(GLuint program);

    void dump_box_shadow_shader(int wp, int hp, float scale);

  public:
    gles_backend_t();
    ~gles_backend_t() override;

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
};

} // namespace wf::pixdecor
