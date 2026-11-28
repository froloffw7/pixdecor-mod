pixdecor_sources = [
    'pixdecor.cpp', 'deco-theme.cpp', 'deco-layout.cpp',
    'deco-cairo.cpp', 'deco-surface.cpp', 'gles-backend.cpp',
    'deco-settings.cpp', 'deco-gtk-theme.cpp', 'gtk_settings.cpp',
    'deco-theme-update.cpp', 'shade-gles.cpp',
]

pixdecor_dependencies = [wayfire]

if vulkan_enabled
    vulkan_shaders = [
        ['shaders/gtk-compute.comp', 'gtk-compute.h', 'gtk_compute_data', ['shaders/decoration.glsl']],
        ['shaders/present.vert', 'present.vert.h', 'present_vert_data', []],
        ['shaders/present.frag', 'present.frag.h', 'present_frag_data', []],
        ['shaders/shade.vert', 'shade.vert.h', 'shade_vert_data', []],
        ['shaders/shade.frag', 'shade.frag.h', 'shade_frag_data', []],
    ]

    foreach shader : vulkan_shaders
        header = custom_target(
            shader[1],
            input: shader[0],
            output: shader[1],
            command: [glslang, '-V', '--vn', shader[2], '@INPUT@', '-o', '@OUTPUT@'],
            depend_files: shader[3])
        pixdecor_sources += header
    endforeach

    pixdecor_sources += ['vulkan-backend.cpp', 'shade-vulkan.cpp']
    pixdecor_dependencies += vulkan_dependency
endif

shared_module('pixdecor',
    pixdecor_sources,
    dependencies: pixdecor_dependencies,
    install: true,
    install_dir: join_paths(get_option('libdir'), 'wayfire'))
