# pixdecor-mod

A modernized window decorator plugin for the Wayfire compositor.

It provides pixel-perfect Server-Side Decorations (SSD) based on GTK theme layouts, including fractional display scaling, titlebar rendering, buttons, borders, shadows, and rounded corners. Rendering happens entirely inside the compositor without an external decoration daemon.

The plugin supports both renderers:

- **GLES** — the existing OpenGL ES implementation.
- **Vulkan** — GTK theme decorations use a compute shader, while shade uses a dedicated graphics pipeline.

## Acknowledgments

This project is an evolutionary continuation of the original `pixdecor` plugin.

- **Concept and original codebase:** Scott Moreau ([@soreau](https://github.com/soreau))
- **Modernization and GTK theming integration:** [@froloffw7](https://github.com/froloffw7)

## Key Features & Architectural Enhancements

- **Backward compatible:** Existing `pixdecor` configuration option names and the original GLES shaders are preserved.
- **GTK-style decoration shader:** Hardware-accelerated box shadows, gradients, borders, and anti-aliased rounded corners.
- **Vulkan GTK backend:** Compute-based decoration generation with active/backdrop box-shadow storage.
- **Vulkan shade backend:** Two-pass graphics rendering with fractional destination coordinates and output scaling.
- **Texture caching:** Unchanged decoration textures are reused until relevant window or theme parameters change.
- **GTK3 theme loader:** A dedicated GTK theme parser decoupled from plugin configuration.
- **Scale-aware layout:** Updated title, button, and layout logic with fractional display scaling.
- **Renderer-neutral text and buttons:** Cairo-generated textures are drawn through Wayfire's renderer-neutral texture API.
- **Optional Vulkan build:** GLES-only installations do not require Vulkan.
- **Link-time optimization:** Enabled by default through Meson `b_lto=true`.
- **Theme configurator:** `gtkdecor_generator` extracts GTK3 theme parameters and generates `pixdecor`-compatible theme data.

## Documentation

- [Project status](docs/project-status.md) — implemented functionality, intentional limitations, and possible next steps.
- [Vulkan architecture](docs/vulkan-architecture.md) — backend separation, shader modules, synchronization, caching, and shade implementation details.

## Installation

### Dependencies

For a GLES build:

- Wayfire development files and wlroots;
- GTK3 development files;
- GLM;
- OpenGL ES development files.

For the Vulkan backend, additionally:

- Wayfire built with Vulkan effects enabled (`WF_HAS_VULKANFX`);
- the custom `wlroots-vkfx` renderer;
- Vulkan headers and loader;
- `glslang` or `glslangValidator` for build-time SPIR-V generation.

The Vulkan wlroots renderer is still experimental.

### Build

Automatic Vulkan detection:

```bash
meson setup build --prefix=/usr -Dvulkan=auto
ninja -C build
sudo ninja -C build install
```

Require Vulkan support:

```bash
meson setup build --prefix=/usr -Dvulkan=enabled
```

Build GLES only:

```bash
meson setup build --prefix=/usr -Dvulkan=disabled
```

LTO is enabled by default. It can be disabled if a toolchain does not support it:

```bash
meson setup build --prefix=/usr -Db_lto=false
```

Restart Wayfire after installation.

## Usage & Theme Sync

1. Disable any other active window decoration plugin in `wayfire.ini`.
2. Add `pixdecor` to the plugin list in the `[core]` section.
3. Select the GTK theme overlay:

```ini
[pixdecor]
overlay_engine = gtk_theme
theme_name = <theme-name>
```

4. Generate theme configuration and assets:

```bash
./build/configurator/gtkdecor_generator --theme=<theme-name> --dark
```

- `--theme=<theme-name>` — name of an installed GTK3 theme.
- `--dark` — use the dark color scheme variant.

Generated configuration and icons are stored in:

```text
~/.config/wayfire/assets/<theme-name>/
```

### Selecting the Wayfire renderer

The renderer is selected when Wayfire starts and cannot be switched at runtime.

Use Vulkan:

```bash
WLR_RENDERER=vulkan wayfire
```

Use GLES:

```bash
WLR_RENDERER=gles2 wayfire
```

With `WLR_RENDERER=auto`, Wayfire selects an available renderer during startup. Pixdecor follows the active Wayfire renderer.

### Vulkan effect support

The Vulkan backend currently supports:

- GTK theme decorations;
- active/backdrop state;
- box shadows, borders, gradients, and rounded corners;
- title text and buttons;
- shade with fractional output scaling;
- flat decoration backgrounds.

Other original effects remain GLES-only and are intentionally left unchanged. See [project status](docs/project-status.md) for details.

## Screenshots

<img width="640" height="101" alt="image" src="https://github.com/user-attachments/assets/90237dbf-cbeb-4e8b-8eae-35556e6f396e" />

*GTK Ark-Dark theme, pixdecor-mod server-side decorations vs GTK client-side decorations.*

<img width="640" height="120" alt="image" src="https://github.com/user-attachments/assets/34212cf1-b5e5-4e39-975a-a0aa589782d6" />

*Stock Wayfire `decor` plugin in the foreground, with the GTK theme in the background.*

<!--img width="640" height="516" alt="image" src="https://github.com/user-attachments/assets/72bb01fa-e13e-4ed0-9061-232c1dd16683" /-->

<img width="640" height="557" alt="image" src="https://github.com/user-attachments/assets/cfbd261f-8b22-4c54-8666-1b115428bfdd" />

*Custom high-contrast test theme with transparency disabled — used to make titlebar, shadows, borders, and rounded corners clearly visible.*

## License

This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.

Original pixdecor is licensed under the MIT License by Scott Moreau.
