/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2024 Scott Moreau <oreaus@gmail.com>
 * - Ported weston-smoke to compute shader set
 * Copyright (c) 2024 Ilia Bozhinov <ammen99@gmail.com>
 * - Awesome optimizations
 * Copyright (c) 2024 Andrew Pliatsikas <futurebytestore@gmail.com>
 * - Ported effect shaders to compute
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
// #define __DEBUG_SHADER__
// #define __DEBUG_SHADER_RENDER__

#include <wayfire/core.hpp>
#include <wayfire/debug.hpp>
#include <wayfire/render.hpp>

#include "deco-theme.hpp"
#include "deco-shader.hpp"

#include "shaders/smoke-shaders.h"
#include "shaders/shaders_gles.h"
#include "shaders/shader_gtk_overlay.h"

#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    #include "deco-vulkan.hpp"
#endif

namespace wf::pixdecor
{

static std::string stitch_smoke_shader(const std::string& source)
{
    return smoke_header + source + effect_run_for_region_main;
}

void setup_shader(GLuint *program, std::string source)
{
    auto compute_shader  = OpenGL::compile_shader(source.c_str(), GL_COMPUTE_SHADER);
    auto compute_program = GL_CALL(glCreateProgram());
    GL_CALL(glAttachShader(compute_program, compute_shader));
    GL_CALL(glLinkProgram(compute_program));

    int s = GL_FALSE;
#define LENGTH 1024 * 128
    char log[LENGTH];
    GL_CALL(glGetProgramiv(compute_program, GL_LINK_STATUS, &s));
    GL_CALL(glGetProgramInfoLog(compute_program, LENGTH, NULL, log));

    if (s == GL_FALSE)
    {
        LOGE("Failed to link shader:\n", source,
            "\nLinker output:\n", log);
    }

    GL_CALL(glDeleteShader(compute_shader));
    *program = compute_program;
}

static void seed_random()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    srandom(ts.tv_nsec);
}

void shader_t::destroy_programs()
{
    if (motion_program != GLuint(-1))
    {
        GL_CALL(glDeleteProgram(motion_program));
        GL_CALL(glDeleteProgram(diffuse1_program));
        GL_CALL(glDeleteProgram(diffuse2_program));
        GL_CALL(glDeleteProgram(project1_program));
        GL_CALL(glDeleteProgram(project2_program));
        GL_CALL(glDeleteProgram(project3_program));
        GL_CALL(glDeleteProgram(project4_program));
        GL_CALL(glDeleteProgram(project5_program));
        GL_CALL(glDeleteProgram(project6_program));
        GL_CALL(glDeleteProgram(advect1_program));
        GL_CALL(glDeleteProgram(advect2_program));
    }

    if (render_program != GLuint(-1))
    {
        GL_CALL(glDeleteProgram(render_program));
    }

    if (render_overlay_program != GLuint(-1))
    {
        GL_CALL(glDeleteProgram(render_overlay_program));
    }

    motion_program = diffuse1_program = diffuse2_program
                   = project1_program = project2_program
                   = project3_program = project4_program
                   = project5_program = project6_program
                   = advect1_program  = advect2_program
                   = render_program   = render_overlay_program
                   = GLuint(-1);
}

const char* effect_type_text(effect_t type);
const char* overlay_engine_text(overlay_t overlay);


void shader_t::create_programs()
{
    destroy_programs();
#ifdef __DEBUG_SHADER__
    LOGW("Effect:  ", effect_type_text(theme_t::effect_type));
    LOGW("Overlay: ", overlay_engine_text(theme_t::overlay_engine));
#endif
    wf::gles::run_in_context([&]
    {
        switch (theme_t::effect_type)
        {
        case effect_t::smoke:
        case effect_t::ink:
            setup_shader(&motion_program, motion_source);
            setup_shader(&diffuse1_program, stitch_smoke_shader(diffuse1_source));
            setup_shader(&diffuse2_program, stitch_smoke_shader(diffuse2_source));
            setup_shader(&project1_program, stitch_smoke_shader(project1_source));
            setup_shader(&project2_program, stitch_smoke_shader(project2_source));
            setup_shader(&project3_program, stitch_smoke_shader(project3_source));
            setup_shader(&project4_program, stitch_smoke_shader(project4_source));
            setup_shader(&project5_program, stitch_smoke_shader(project5_source));
            setup_shader(&project6_program, stitch_smoke_shader(project6_source));
            setup_shader(&advect1_program,  stitch_smoke_shader(advect1_source));
            setup_shader(&advect2_program,  stitch_smoke_shader(advect2_source));
            setup_shader(&render_program, std::string(render_source) + effect_run_for_region_main);
            break;

        case effect_t::clouds:
            setup_shader(&render_program, render_source_clouds);
            break;
        case effect_t::halftone:
            setup_shader(&render_program, render_source_halftone);
            break;
        case effect_t::pattern:
            setup_shader(&render_program, render_source_pattern);
            break;
        case effect_t::lava:
            setup_shader(&render_program, render_source_lava);
            break;
        case effect_t::hex:
            setup_shader(&render_program, render_source_hex);
            break;
        case effect_t::zebra:
            setup_shader(&render_program, render_source_zebra);
            break;
        case effect_t::neural_network:
            setup_shader(&render_program, render_source_neural_network);
            break;
        case effect_t::hexagon_maze:
            setup_shader(&render_program, render_source_hexagon_maze);
            break;
        case effect_t::raymarched_truchet:
            setup_shader(&render_program, render_source_raymarched_truchet);
            break;
        case effect_t::neon_pattern:
            setup_shader(&render_program, render_source_neon_pattern);
            break;
        case effect_t::neon_rings:
            setup_shader(&render_program, render_source_neon_rings);
            break;
        case effect_t::deco:
            setup_shader(&render_program, render_source_deco);
            break;
        case effect_t::none:
            switch (theme_t::overlay_engine)
            {
            case overlay_t::rounded_corners:
                setup_shader(&render_overlay_program, rounded_corner_overlay);
                break;
            case overlay_t::beveled_glass:
                setup_shader(&render_overlay_program, beveled_glass_overlay);
                break;
            case overlay_t::gtk_theme:
#ifdef __DEBUG_SHADER__
                LOGW("setup GTK theme shader");
#endif
                setup_shader(&render_overlay_program, gtk_overlay);
                upload_box_shadow_static(render_overlay_program);
                break;
            case overlay_t::none:
                break;
            }
        }
    });
}

shader_t::shader_t()
        : px_width(-1)
        , px_height(-1)
{
    motion_program = diffuse1_program = diffuse2_program = project1_program =
        project2_program     = project3_program = project4_program = project5_program =
            project6_program = advect1_program = advect2_program = render_program =
                render_overlay_program = GLuint(-1);

    texture = b0u = b0v = b0d = b1u = b1v = b1d = GLuint(-1);

#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    if (!wf::get_core().is_vulkan())
#endif
    {
        create_programs();
    }
    seed_random();
}

shader_t::~shader_t()
{
    destroy_programs();
    destroy_textures();
}

void shader_t::create_textures()
{
    GL_CALL(glGenTextures(1, &texture));
    GL_CALL(glGenTextures(1, &b0u));
    GL_CALL(glGenTextures(1, &b0v));
    GL_CALL(glGenTextures(1, &b0d));
    GL_CALL(glGenTextures(1, &b1u));
    GL_CALL(glGenTextures(1, &b1v));
    GL_CALL(glGenTextures(1, &b1d));
}

void shader_t::destroy_textures()
{
    if (texture != GLuint(-1))
    {
        GL_CALL(glDeleteTextures(1, &texture));
        texture = GLuint(-1);
    }

    if (b0u == GLuint(-1))
    {
        return;
    }

    GL_CALL(glDeleteTextures(1, &b0u));
    GL_CALL(glDeleteTextures(1, &b0v));
    GL_CALL(glDeleteTextures(1, &b0d));
    GL_CALL(glDeleteTextures(1, &b1u));
    GL_CALL(glDeleteTextures(1, &b1v));
    GL_CALL(glDeleteTextures(1, &b1d));

    b0u = b0v = b0d = b1u = b1v = b1d = GLuint(-1);
}

int round_up_div(int a, int b)
{
    return (a + b - 1) / b;
}

void shader_t::dispatch_region(const wf::region_t& region)
{
    std::vector<int> values;

    int max_x = 0;
    int max_y = 0;

    for (auto& box : region)
    {
        auto rect = wlr_box_from_pixman_box(box);
        values.push_back(rect.x);
        values.push_back(rect.y);
        values.push_back(rect.width);
        values.push_back(rect.height);

        if (rect.width > rect.height)
        {
            values.push_back(0); // xy will not be flipped in compute shader
            max_x = std::max(max_x, rect.width);
            max_y = std::max(max_y, rect.height);
        } else
        {
            values.push_back(1); // xy will be flipped in compute shader
            max_x = std::max(max_x, rect.height);
            max_y = std::max(max_y, rect.width);
        }
    }

    if (values.size() / 5 > 4)
    {
        LOGE("Error: too many regions");
        return;
    }

    GL_CALL(glUniform1iv(10, values.size(), values.data()));
    GL_CALL(glDispatchCompute(round_up_div(max_x, 16), round_up_div(max_y, 16), values.size() / 5));
    GL_CALL(glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT));
}

void shader_t::render_region(GLuint program, const wf::region_t& region, const wf::dimensions_t& size)
{
    GL_CALL(glUseProgram(program));
    GL_CALL(glUniform1i(5, size.width));
    GL_CALL(glUniform1i(6, size.height));
    dispatch_region(region);
}

void shader_t::recreate_textures()
{
    if ((px_width <= 0) || (px_height <= 0))
    {
        return;
    }

    destroy_textures();

    create_textures();

    GL_CALL(glActiveTexture(GL_TEXTURE0 + 0));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, texture));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));

    if ((theme_t::effect_type == effect_t::none) && (theme_t::overlay_engine == overlay_t::gtk_theme))
    {
        // GLM: Wrap mode.
        // The code sets only NEAREST filters;
        // wrap remains the default GL_REPEAT.
        // With a quad whose coordinates are exactly 0..1, the edge texels may be sampled
        // from the opposite edge (u=1.0 is the boundary).
        GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
        GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    }
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, px_width, px_height));

	bool fluid = (theme_t::effect_type == effect_t::smoke) || (theme_t::effect_type == effect_t::ink);
    if (!fluid)
    {
        return;
    }
    // smoke / ink
    GLuint fb;
    GL_CALL(glGenFramebuffers(1, &fb));
    GL_CALL(glBindFramebuffer(GL_FRAMEBUFFER, fb));

    wf::color_t clear_color{0, 0, 0, 0};
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, texture, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);

    GL_CALL(glActiveTexture(GL_TEXTURE0 + 1));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b0u));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b0u, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);
    GL_CALL(glActiveTexture(GL_TEXTURE0 + 2));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b0v));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b0v, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);
    GL_CALL(glActiveTexture(GL_TEXTURE0 + 3));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b0d));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b0d, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);
    GL_CALL(glActiveTexture(GL_TEXTURE0 + 4));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b1u));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b1u, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);
    GL_CALL(glActiveTexture(GL_TEXTURE0 + 5));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b1v));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b1v, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);
    GL_CALL(glActiveTexture(GL_TEXTURE0 + 6));
    GL_CALL(glBindTexture(GL_TEXTURE_2D, b1d));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST));
    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST));
    GL_CALL(glTexStorage2D(GL_TEXTURE_2D, 1, GL_R32F, px_width, px_height));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, b1d, 0));
    OpenGL::clear(clear_color, GL_COLOR_BUFFER_BIT);

    GL_CALL(glDeleteFramebuffers(1, &fb));
}

void shader_t::render(const wf::scene::render_instruction_t& data,
                      const wf::geometry_t& rectangle, float scale)
{
#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    if (wf::get_core().is_vulkan())
    {
        if (texture_valid && vulkan_backend)
        {
            vulkan_backend->render(data, rectangle);
        }
        return;
    }
#endif

    if (!texture_valid)
    {
        return;
    }

#if 0
    // --- quad: physical 1:1 with the texture ---
    // origin — on a whole physical pixel (damps phase jitter with
    // fractional scale; floor(+0.5) — house convention);
    // size — exactly in texels px_width×px_height (damps stretch drift
    // at the far edge of the window).
    wf::geometry_t q;
    q.x      = px_round<double>(scale * rectangle.x) / scale;
    q.y      = px_round<double>(scale * rectangle.y) / scale;
    q.width  = px_round<double>(scale * rectangle.width)  / scale;
    q.height = px_round<double>(scale * rectangle.height) / scale;
    LOGW(fmt_geom(rectangle, " shader::render() rect"), " scale=", scale, fmt_geom(q, " tex"));
    // draw q; expand the node bbox for damage by 1px (the quad may protrude up to 0.5px)
    OpenGL::render_transformed_texture(wf::gles_texture_t{texture}, q,
        wf::gles::render_target_orthographic_projection(data.target), glm::vec4{1},
        OpenGL::TEXTURE_TRANSFORM_INVERT_Y | OpenGL::RENDER_FLAG_CACHED);
#else
    OpenGL::render_transformed_texture(wf::gles_texture_t{texture}, rectangle,
        wf::gles::render_target_orthographic_projection(data.target), glm::vec4{1},
        OpenGL::TEXTURE_TRANSFORM_INVERT_Y | OpenGL::RENDER_FLAG_CACHED);
#endif
    data.pass->custom_gles_subpass(data.target, [data]
    {
        wf::gles::for_each_scissor_rect(data.target, data.damage, [] ()
        {
            OpenGL::draw_cached();
        });
    });

    OpenGL::clear_cached();
}

#ifdef __DEBUG_SHADER_RENDER__

void shader_t::dump_box_shadow_shader(int Wp, int Hp, float scale)
{
    GLuint fbo; GLint old_fbo;
    GL_CALL(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &old_fbo));
    GL_CALL(glGenFramebuffers(1, &fbo));
    GL_CALL(glBindFramebuffer(GL_FRAMEBUFFER, fbo));
    GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0));
    std::vector<float> px((size_t)Wp * Hp * 4);
    GL_CALL(glReadPixels(0, 0, Wp, Hp, GL_RGBA, GL_FLOAT, px.data()));
    GL_CALL(glBindFramebuffer(GL_FRAMEBUFFER, old_fbo));
    GL_CALL(glDeleteFramebuffers(1, &fbo));

    // ============================================================
    // DUMP CONVENTION (must read):
    //  - shader coordinates: CSS pixels (scale=1!), origin at top-left
    //  - texture is stored with a Y FLIP (GL convention, origin at bottom):
    //    memory[y] = shader[Hp-1-y]
    //  - px_at() takes SHADER COORDINATES and flips them itself;
    //    all anchors/profiles below are given in shader coordinates.
    //  - alpha read: channel A; rgb — premultiplied (if premultiply
    //    is enabled in the shader) — compare levels by A.
    // ============================================================

    // anchor point in shader coordinates → address in memory (flip):
    auto px_at = [&](float xf, float yf) {
        int x = (int)(xf + 0.5f);
        int y = (int)(yf + 0.5f);
        x = std::clamp(x, 0, Wp - 1);
        y = std::clamp(y, 0, Hp - 1);
        int mem_y = y; // Hp - 1 - y;                       // flip: shader → memory
        const float* p = &px[((size_t)mem_y * Wp + x) * 4];
        char buf[64];
        snprintf(buf, sizeof(buf), "(%.3f,%.3f,%.3f,%.3f)", p[0], p[1], p[2], p[3]);
        return std::string(buf);
    };

    // alpha in shader coordinates (flip inside):
    auto alpha_at = [&](float xf, float yf) {
        int x = (int)(xf + 0.5f);
        int y = (int)(yf + 0.5f);
        x = std::clamp(x, 0, Wp - 1);
        y = std::clamp(y, 0, Hp - 1);
        int mem_y = y; // Hp - 1 - y;                       // flip: shader → memory
        return px[((size_t)(mem_y) * Wp + x) * 4 + 3];
    };

    // --- 1. uniforms: what is actually in the program ---
    float v1, v2[4], v3[4], v4[7], v5, v6, v7[4],
        v8[4], v9[4], v10[4], v11[4], v12[4]; // v13, v14;
    GL_CALL(glGetUniformfv(render_overlay_program, 1,  &v1));   // title_height (28 CSS)
    GL_CALL(glGetUniformfv(render_overlay_program, 2,   v2));   // titlebar border (0,0,1,0)
    GL_CALL(glGetUniformfv(render_overlay_program, 3,   v3));   // titlebar shadow(inset)
    GL_CALL(glGetUniformfv(render_overlay_program, 4,   v4));   // border (1,3,3,1)
    GL_CALL(glGetUniformfv(render_overlay_program, 5,  &v5));   // width
    GL_CALL(glGetUniformfv(render_overlay_program, 6,  &v6));   // height
    GL_CALL(glGetUniformfv(render_overlay_program, 7,   v7));   // radius (3,3,0,0)

    GL_CALL(glGetUniformfv(render_overlay_program, 8,   v8));   // titlebar background color
    GL_CALL(glGetUniformfv(render_overlay_program, 9,   v9));   // titlebar border color
    GL_CALL(glGetUniformfv(render_overlay_program, 10,  v10));  // titlebar shadow color
    GL_CALL(glGetUniformfv(render_overlay_program, 11,  v11));  // border color

    GL_CALL(glGetUniformfv(render_overlay_program, 12,  v12));  // u_margins (23,23,23-+8,23-8)
    //GL_CALL(glGetUniformfv(render_overlay_program, 13, &v13));  // offset_y (8/5)
    //GL_CALL(glGetUniformfv(render_overlay_program, 14, &v14));  // shadow_size (23)

    int v15;
    GL_CALL(glGetUniformiv(render_overlay_program, 15, &v15));  // shodow count
    float v16[4], v20[4];
    GL_CALL(glGetUniformfv(render_overlay_program, 16,  v16));  // border shadow
    GL_CALL(glGetUniformfv(render_overlay_program, 20,  v20));  // border shadow color

    // --- 2. shader geometry in CSS (for anchors) ---
    const float shadow_top = scale * v12[3];             //  23-8 = 15: top of the WINDOW
    const float win_l      = scale * v12[0];             //  23: left edge of the window
    const float win_r      = (float)Wp - scale * v12[1]; // 423: right edge of the window
    const float win_b      = (float)Hp - scale * v12[2]; // 374-(23+8) = 343: bottom of the window

    // --- 3. profiles: vertical at the left edge (x = win_l - 3, behind the ring) ---
    std::string prof;
    const float px_col = win_l - 3.0f;
    for (float y = 0; y < 60 && y < Hp; y += 4)      // top of the buffer (shader coords)
        prof += std::to_string((int)y) + ":" +
                std::to_string(alpha_at(px_col, y)) + " ";
    prof += " | ";
    for (float y = Hp - 70; y < Hp; y += 4)          // bottom of the buffer
        prof += std::to_string((int)y) + ":" +
                std::to_string(alpha_at(px_col, y)) + " ";

    // --- 4. horizontal profile (middle of the WINDOW height, not the buffer!) ---
    std::string hprof;
    const float prof_y = 0.5f * (shadow_top + win_b); // middle of the window
    for (float x = 0; x < win_l + 12 && x < Wp; x += 2)   // up to just past the window edge
        hprof += std::to_string((int)x) + ":" +
                 std::to_string(alpha_at(x, prof_y)) + " ";

    // --- 5. anchors in shader coordinates (CSS) ---
    LOGW("\n****** DUMP ******** (conv: CSS px, flip Y, alpha=ch A)",
         "\n  uni: width=", v5, " height=", v6,
         "\n       titlebar: h=", v1,
         " border=", v2[0], ',', v2[1], ',', v2[2], ',', v2[3],
         " shadow=", v3[0], ',', v3[1], ',', v3[2], ',', v3[3],
         "\n       decoration:",
         " border=", v4[0], ',', v4[1], ',', v4[2], ',', v4[3],
         " radius=", v7[0], ',', v7[1], ',', v7[2], ',', v7[3],
         "\n       margins: left=", v12[0], " right=", v12[1], " bottom=", v12[2], " top=", v12[3],
         "\n       box-shadow:  cnt=", v15,
         " off_x=", v16[0], " off_y=", v16[1], " σ=", v16[2]," spread=", v16[3],
         " r=", v20[0], " g=", v20[1], " b=", v20[2]," a=", v20[3],
         "\n  tex: Wp=", Wp, " Hp=", Hp,
         " window=[", (int)win_l, "..", (int)win_r, "] x [",
         (int)shadow_top, "..", (int)win_b, "]",
         "\n  ring_top=",     px_at(0.5f * (win_l + win_r), shadow_top - 1.0f),
         "\n  ring_left=",    px_at(win_l - 1.0f, 0.5f * (shadow_top + win_b)),
         "\n  ring_bottom=",  px_at(0.5f * (win_l + win_r), win_b + 1.0f),
         "\n  hilite=",       px_at(0.5f * (win_l + win_r), shadow_top + 0.5f),
         "\n  titlebar_mid=", px_at(0.5f * (win_l + win_r), 0.5f * (shadow_top + v1)),
         "\n  darkline=",     px_at(0.5f * (win_l + win_r), v1 - 0.5f),
         "\n  client=",       px_at(0.5f * (win_l + win_r), v1 + 4.0f),
         "\n  shadowL=",      px_at(win_l - 4.0f, 0.5f * (shadow_top + win_b)),
         "\n  shadowB=",      px_at(0.5f * (win_l + win_r), win_b + 4.0f),
         "\n  ds_map_check: d(x=win_l-3)≈", 3.0f, " expected cov≈0.43 at σ=15",
         "\n  V-prof(x=", (int)px_col, "): ", prof,
         "\n  H-prof(y=", (int)prof_y, "): ", hprof);
}

#endif

static const auto glUniformColor(GLint location, const color_t& c)
{
    return glUniform4f(location, c.r, c.g, c.b, c.a);
}

static const auto glUniformBorder(GLint location, const css::sides_t& b)
{
    return glUniform4f(location, b.top, b.right, b.bottom, b.left);
}

static const auto glUniformRadius(GLint location, const css::corners_t& r)
{
    return glUniform4f(location, r.top_left, r.top_right, r.bottom_right, r.bottom_left);
}

static const auto glUniformMargins(GLint location, const css::sides_t& m) // auto - c++20
{
    return glUniform4f(location, m.left, m.right, m.bottom, m.top); // structure fields in order
}

static const auto glUniformShadow(GLint location, const css::shadow_t& s)
{
    constexpr double π = 3.14159265358979323846; // Source - https://stackoverflow.com/a/49778398
    float r = s.blur_radius;
    float σ = (r * 3.0 * std::sqrt(2.0 * π) / 4.0) * 0.5;
    return glUniform4f(location, s.x_offset, s.y_offset, σ, s.spread_radius);
}

void shader_t::upload_box_shadow_static(GLuint program) // TODO, const PluginSettings& s)
{
    GL_CALL(glUseProgram(program));
#ifdef __DEBUG_SHADER__
    LOGW("upload_box_shadow_static()");
#endif
    // theme geometry (independent of the window)
    const auto& tb{ theme_t::titlebar };
    // titlebar border width (T,R,B,L): 0 0 1px 0
    GL_CALL(glUniformBorder(2,  tb.border.width));
    // TODO Active/backdrop
    if ((tb.shadows.size() == 1) && tb.shadows[0].is_inset)
    {
        GL_CALL(glUniformShadow(3, tb.shadows[0]));
        GL_CALL(glUniformColor(10, tb.shadows[0].color));
    } else {
        LOGW("Non-inset or multiple titlebar shadows are not supported");
        GL_CALL(glUniform4f(3,  0.0f, 0.0f, 0.0f, 0.0f));
        GL_CALL(glUniform4f(10, 0.0f, 0.0f, 0.0f, 0.0f));
    }

    GL_CALL(glUniformMargins(12, theme_t::gtk_margins));     // window margins
    // GL_CALL(glUniform1f(13, theme_t::deco_params.size));  // shadow width    = 23
}

bool shader_t::update_gtk(const wf::scene::render_instruction_t& data,
                          const wf::geometry_t& rectangle, float scale,
                          bool activated, double title_height, bool render_decorations)
{
    texture_valid = false;

#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    if (wf::get_core().is_vulkan())
    {
        if (!vulkan_backend)
        {
            vulkan_backend = std::make_unique<vulkan_backend_t>();
        }
        texture_valid = vulkan_backend->update(
            rectangle, scale, activated, title_height, render_decorations);
        return texture_valid;
    }
#endif

    if ((rectangle.width > 0) && (rectangle.height > 0))
    {
        wf::gles::run_in_context([&]
        {
            wf::gles::bind_render_buffer(data.target);
            // texture — physical: dimensions include scale
            // same floor(+0.5) contract
            const int W = px_round<int>(rectangle.width  * scale);
            const int H = px_round<int>(rectangle.height * scale);
            if ((W != px_width) || (H != px_height))
            {
                px_width  = W;
                px_height = H;
                recreate_textures();
            }
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 0));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, texture));

// const GLenum f = (scale == data.target.scale) ? GL_NEAREST : GL_LINEAR;
// GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));
// GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));

            GL_CALL(glBindImageTexture(0, texture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F));

            GL_CALL(glUseProgram(render_overlay_program));

            // Parameter breakdown (magic values)
            // (unit)    — image unit number,
            // (texture) — texture name, and name 0 in GL means "empty" (like nullptr) for unbind
            // (level)   — glTexStorage2D(…, 1, …) allocated exactly one level.
            // (layered) — must be FALSE for 2D textures
            // (layer)   — irrelevant for 2D textures
            // (access)  — write/read; GL_WRITE_ONLY is write-only
            // (format)  — byte layout seen by imageStore/imageLoad: GL_RGBA32F
            //             4 channels × 32-bit float = 16 bytes per texel.
            //             It participates in the "consistency triangle",
            //             which must line up in exactly three places:
            //             glTexStorage2D(..., GL_RGBA32F, ...) ↔ this call ↔ layout(rgba32f) in the shader.
            // GL_CALL(glBindImageTexture(0, texture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F));

            // per-frame uniforms (CSS, scale will be applied in the shader)
            GL_CALL(glUniform1f(1,  title_height)); // titlebar_h = 28
            GL_CALL(glUniform1i(5,  W));
            GL_CALL(glUniform1i(6,  H));

            // palette
            const auto& tb{ theme_t::titlebar };
            const auto& b{ activated ? tb.border : tb.border_backdrop };
            const auto& bg{ activated ? tb.background : tb.background_backdrop };

            GL_CALL(glUniformColor(8,  bg.color));
            GL_CALL(glUniformColor(9,  b.color));     // Titlebar border color
            if (bg.with_gradient && bg.stops.size() == 2) {
                // other directions are not supported and should be abandoned durions settings loading
                if (bg.direction == css::gradient_direction_t::to_top) {
                    GL_CALL(glUniformColor(13, bg.stops[0].color)); // titlebar bottom gradient
                    GL_CALL(glUniformColor(14, bg.stops[1].color)); // titlebar top gradient
                } else {
                    GL_CALL(glUniformColor(13, bg.stops[1].color)); // titlebar bottom gradient
                    GL_CALL(glUniformColor(14, bg.stops[0].color)); // titlebar top gradient
                }
            } else { // Transparent gradient colors
                GL_CALL(glUniform4f(13, 0.0f, 0.0f, 0.0f, 0.0f));
                GL_CALL(glUniform4f(14, 0.0f, 0.0f, 0.0f, 0.0f));
            }
            if (render_decorations) {
                // display borders and shadows
                const auto& d{ activated ? theme_t::decoration
                                         : theme_t::decoration_backdrop };
                GL_CALL(glUniformBorder(4, d.border.width));
                GL_CALL(glUniformRadius(7, d.border.radius));
                GL_CALL(glUniformColor(11, d.border.color)); // Frame border color

                GLint j = 0;
                for (size_t i = 0; i < d.shadows.size(); i++) {

                    const auto& s{ d.shadows[i] };
                    if (s.color.a > 0) {
                        GL_CALL(glUniformShadow(16 + j, s));
                        GL_CALL(glUniformColor(20 + j, s.color));
                        if (++j == 4) break;
                    }
                    GL_CALL(glUniform1i(15, j));
                }
            } else {
                GL_CALL(glUniformBorder(4, {0,0,0,0}));
                // TODO check with GTK CSD
                GL_CALL(glUniformRadius(7, {0,0,0,0}));
                GL_CALL(glUniform1i(15, 0));
            }

            GL_CALL(glUniform1f(25, scale));

            GL_CALL(glDispatchCompute(round_up_div(W, 16),
                                      round_up_div(H, 16), 1));

            GL_CALL(glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT |
                                    GL_SHADER_IMAGE_ACCESS_BARRIER_BIT));

#ifdef __DEBUG_SHADER_RENDER__

static bool dumped = false;
if (!dumped && activated) {
    dumped = true;
    LOGW(fmt_geom(rectangle, "render_texture(): rectangle"), fmt_geom(data.target.geometry, " target"), " target scale=", data.target.scale,
    "\n\ttitle_height=", title_height);
    dump_box_shadow_shader(W, H, scale);
}

#endif
            GL_CALL(glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F));

            GL_CALL(glUseProgram(0));
        });
        texture_valid = true;
        return true;
    }

    return false;
}

bool shader_t::update_effects(const wf::scene::render_instruction_t& data,
                              const wf::geometry_t& rectangle, float scale,
                              bool activated, std::optional<wf::pointf_t> pt,
                              int title_height, int border_size, int shadow_size)
{
    texture_valid = false;

#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    if (wf::get_core().is_vulkan())
    {
        // The first Vulkan backend covers the GTK decoration shader. Other
        // GLES-only effects are skipped instead of entering a GLES context.
        return false;
    }
#endif

	bool fluid = (theme_t::effect_type == effect_t::smoke) || (theme_t::effect_type == effect_t::ink);

    if ((rectangle.width <= 0) || (rectangle.height <= 0))
    {
        return false;
    }
    // pixdecor shaders doesn't support scale yet
    scale = 1.0;
    constexpr int diffuse_iterations = 2;

    wf::gles::run_in_context([&]
    {
        wf::gles::bind_render_buffer(data.target);

        const int W = px_round<int>(scale * rectangle.width);
        const int H = px_round<int>(scale * rectangle.height);
        if ((W != px_width) || (H != px_height))
        {
            px_width  = W;
            px_height = H;
            recreate_textures();
        }
        const double px_title_height = scale * title_height;
        const double px_border_size  = scale * border_size;
        const double px_shadow_size  = scale * shadow_size;
        const double px_radius = 0.5 * px_shadow_size;

        GL_CALL(glActiveTexture(GL_TEXTURE0 + 0));
        GL_CALL(glBindTexture(GL_TEXTURE_2D, texture));
        // Bind texture #0 in read/write mode
        GL_CALL(glBindImageTexture(0, texture, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F));

        if (fluid)
        {
            const wf::geometry_t nonshadow_rect = wf::geometry_t{
                .x      = static_cast<double>(px_shadow_size),
                .y      = static_cast<double>(px_shadow_size),
                .width  = static_cast<double>(W - 2 * px_shadow_size),
                .height = static_cast<double>(H - 2 * px_shadow_size)};

            wf::geometry_t client_rect = {
                .x      = static_cast<double>(px_shadow_size + px_border_size),
                .y      = static_cast<double>(px_shadow_size + px_border_size + px_title_height),
                .width  = static_cast<double>(W - 2 * px_border_size - 2 * px_shadow_size),
                .height = static_cast<double>(H - 2 * px_border_size - 2 * px_shadow_size - px_title_height)};

            wf::region_t border_region = wf::to_integer_box(nonshadow_rect);
            border_region ^= wf::to_integer_box(client_rect);
            border_region.expand_edges(scale);
            border_region &= wf::to_integer_box(nonshadow_rect);

            wf::point_t point;
            // gate: check BEFORE any conversion
            if (pt) {
                point = { px_round<int>(scale * pt->x),
                          px_round<int>(scale * pt->y) };
            } else {
                // the shader protocol — the only place where it lives
                point = { INT_MIN, INT_MIN };
            }
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 1));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b0u));
            GL_CALL(glBindImageTexture(1, b0u, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 2));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b0v));
            GL_CALL(glBindImageTexture(2, b0v, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 3));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b0d));
            GL_CALL(glBindImageTexture(3, b0d, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 4));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b1u));
            GL_CALL(glBindImageTexture(4, b1u, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 5));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b1v));
            GL_CALL(glBindImageTexture(5, b1v, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 6));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, b1d));
            GL_CALL(glBindImageTexture(6, b1d, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32F));

            if ((point.x >= px_radius) && (point.y >= px_radius))
            {
                GL_CALL(glUseProgram(motion_program));
                // upload stuff
                GL_CALL(glUniform1i(1, px_title_height + px_border_size + px_shadow_size));
                GL_CALL(glUniform1i(2, px_border_size + px_shadow_size));
                GL_CALL(glUniform1i(3, point.x));
                GL_CALL(glUniform1i(4, point.y));
                GL_CALL(glUniform1i(5, W));
                GL_CALL(glUniform1i(6, H));
                GL_CALL(glUniform1i(7, random()));
                GL_CALL(glUniform1i(8, random()));
                GL_CALL(glUniform1i(9, px_shadow_size));
                GL_CALL(glDispatchCompute(1, 1, 1));
                GL_CALL(glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT));
            }
            const wf::dimensions_t dims{ W, H };
            for (int k = 0; k < diffuse_iterations; k++)
            {
                render_region(diffuse1_program, border_region, dims);
            }

            render_region(project1_program, border_region, dims);
            for (int k = 0; k < diffuse_iterations; k++)
            {
                render_region(project2_program, border_region, dims);
            }

            render_region(project3_program, border_region, dims);
            render_region(advect1_program, border_region, dims);
            render_region(project4_program, border_region, dims);
            for (int k = 0; k < diffuse_iterations; k++)
            {
                render_region(project5_program, border_region, dims);
            }

            render_region(project6_program, border_region, dims);
            for (int k = 0; k < diffuse_iterations; k++)
            {
                render_region(diffuse2_program, border_region, dims);
            }

            render_region(advect2_program, border_region, dims);

            GL_CALL(glUseProgram(render_program));

            wf::color_t decoration_color = theme_t::decoration_color(activated);

            GL_CALL(glUniform1i(4, theme_t::is_ink_effect()));
            GL_CALL(glUniformColor(8, theme_t::effect_color));
            GL_CALL(glUniformColor(9, decoration_color));

            dispatch_region(border_region);

        } else if (theme_t::effect_type != effect_t::none)
        {
            GL_CALL(glUseProgram(render_program));

            GL_CALL(glUniform1i(1, px_title_height + px_border_size + px_shadow_size));
            GL_CALL(glUniform1i(2, px_border_size + px_shadow_size));
            GL_CALL(glUniform1i(5, W));
            GL_CALL(glUniform1i(6, H));
            GL_CALL(glUniform1i(7, px_shadow_size));
            GL_CALL(glUniform1f(9,
                theme_t::effect_animation_enabled ? ((wf::get_current_time() & 0x5FFFFFFF) / 30.0) : 0.0));
            GL_CALL(glDispatchCompute(W / 15, H / 15, 1));
            // Or ?
            //GL_CALL(glDispatchCompute(round_up_div(W, 16),
            //                          round_up_div(H, 16), 1));
            GL_CALL(glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT));

        } else if (theme_t::overlay_engine != overlay_t::none)
        {
            // "Fill" the border of the texture with color
            GLuint fb;
            wf::color_t decoration_color = theme_t::decoration_color(activated);
            GL_CALL(glGenFramebuffers(1, &fb));
            GL_CALL(glBindFramebuffer(GL_FRAMEBUFFER, fb));
            GL_CALL(glActiveTexture(GL_TEXTURE0 + 0));
            GL_CALL(glBindTexture(GL_TEXTURE_2D, texture));
            GL_CALL(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                           GL_TEXTURE_2D, texture, 0));
            OpenGL::clear(decoration_color, GL_COLOR_BUFFER_BIT);
            GL_CALL(glDeleteFramebuffers(1, &fb));
        }

        if (theme_t::overlay_engine != overlay_t::none)
        {
            GL_CALL(glUseProgram(render_overlay_program));

            GL_CALL(glUniform1i(1, px_shadow_size + px_border_size + px_title_height));
            GL_CALL(glUniform1i(2, px_shadow_size + px_border_size));
            GL_CALL(glUniform1i(5, W));
            GL_CALL(glUniform1i(6, H));

            if (theme_t::overlay_engine == overlay_t::rounded_corners)
            {
                GL_CALL(glUniform1i(7, px_round<int>(scale * theme_t::corner_radius)));
                GL_CALL(glUniform1i(8, px_round<int>(scale * theme_t::blur_radius)));
                GL_CALL(glUniformColor(9, theme_t::shadow_color)); // Frame border color
            }

            GL_CALL(glDispatchCompute(round_up_div(W, 16),
                                      round_up_div(H, 16), 1));
            GL_CALL(glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT));
        }
        // Unbind texture #0
        GL_CALL(glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F));

        GL_CALL(glUseProgram(0));
    });

    texture_valid = true;
    return true;
}

void shader_t::effect_changed()
{
    texture_valid = false;

#if defined(PIXDECOR_HAS_VULKAN) && PIXDECOR_HAS_VULKAN
    if (wf::get_core().is_vulkan())
    {
        vulkan_backend.reset();
        return;
    }
#endif

    create_programs();
    wf::gles::run_in_context([&]
    {
        recreate_textures();
    });
}

} // namespace wf::pixdecor

