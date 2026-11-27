project(
    'pixdecor',
    'c',
    'cpp',
    version: '2.0.0',
    license: 'MIT',
    meson_version: '>=0.59.0',
    default_options: [
        'cpp_std=c++17',
        'c_std=c11',
        'b_lto=true',
    ],
)

add_project_arguments(['-DWLR_USE_UNSTABLE'], language: ['cpp', 'c'])
add_project_arguments(['-DWAYFIRE_PLUGIN'], language: ['cpp', 'c'])
add_project_link_arguments(['-rdynamic','-fPIC'], language:'cpp')

wayfire = dependency('wayfire', version: '>=0.11.0')
glm    = dependency('glm')

cc = meson.get_compiler('c')
vulkan_requested = get_option('vulkan')
wayfire_has_vulkan = cc.compiles('''
#if defined(WF_USE_CONFIG_H)
#include <config.h>
#else
#include <wayfire/config.h>
#endif
#if !defined(WF_HAS_VULKANFX) || !WF_HAS_VULKANFX
#error Wayfire was built without Vulkan effects
#endif
int main(void) { return 0; }
''', dependencies: wayfire, name: 'Wayfire Vulkan API')

vulkan_dependency = dependency('vulkan', required: vulkan_requested)
glslang = find_program('glslang', 'glslangValidator', required: vulkan_requested)
vulkan_enabled = wayfire_has_vulkan and vulkan_dependency.found() and glslang.found()
if vulkan_requested.enabled() and not vulkan_enabled
    error('Vulkan support was requested but Wayfire, Vulkan, or glslang is unavailable')
endif

if vulkan_enabled
    add_project_arguments(['-DPIXDECOR_HAS_VULKAN=1'], language: ['cpp', 'c'])
endif

subdir('src')
subdir('metadata')
subdir('locale')
subdir('configurator')
