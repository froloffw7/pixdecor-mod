# pixdecor-mod Project Status / Состояние проекта pixdecor-mod

[English](#english) · [Русский](#russian)

## <a id="english"></a>English

Last updated: **2026-11-27**

### Current goal

Integration of Vulkan into pixdecor alongside the existing GLES renderer. Wayfire selects the renderer at startup, so the plugin supports two independent paths:

- Wayfire with GLES — the existing implementation;
- Wayfire with Vulkan — the new implementation for GTK theme and shade.

There is no on-the-fly renderer switching.

### Implemented

#### Build

- The Vulkan path is optional and is enabled only for Vulkan-enabled Wayfire.
- LTO is enabled via Meson `b_lto=true` (`-flto` for GCC/Clang).
- SPIR-V is generated from GLSL at build time with `glslangValidator`.
- The GLES build does not require Vulkan and still builds against Wayfire 0.11.
- The Vulkan build has been verified against a local Wayfire 0.12 with `wlroots-vkfx`.

#### Backend architecture

- `simple_decoration_node_t` owns a common `decoration_backend_t` and selects the implementation once.
- `gles_backend_t` contains only GLES code, while `vulkan_backend_t` contains only Vulkan code.
- The titlebar, buttons, and flat background use renderer-neutral APIs.
- Cairo text uses grayscale antialiasing and bilinear filtering for identical GLES and Vulkan output.
- GLES and Vulkan shade rendering are isolated in `shade-gles.cpp` and `shade-vulkan.cpp`; `deco-shade.hpp` contains only common logic and consumes the `rendered`, `fallback_required`, or `inactive` result without querying the renderer directly.

#### GTK theme

- A compute shader fills the GTK decoration texture.
- A separate graphics subpass writes the texture to the Wayfire render target.
- The main parameters are passed via push constants.
- Active/backdrop box-shadow sets are stored in a storage buffer.
- The title and buttons use the renderer-neutral `add_texture`.
- A regular flat background uses `add_rect`.

#### Caching

- `update_texture` tracks whether a recalculation is needed.
- `texture_valid` allows use of the ready texture.
- The cache is invalidated when window state, size, scale, theme, or effect changes.
- Animated smoke/ink effects are updated every frame in GLES.
- A failed update is not masked: the cache flag remains invalid.

#### Shade

- The GLES path retains its two-pass rendering structure.
- A separate graphics pipeline has been added for Vulkan.
- Fractional destination coordinates are preserved during animation.
- Source box, UV transform, transfer function, primaries, and luminance multiplier are supported.
- The source texture is obtained at `data.target.scale`, so shade supports fractional output scale in both branches.
- Starting or reversing the animation explicitly requests `view->damage()`, so native Wayland clients do not depend on incidental surface damage.
- If a Vulkan pipeline cannot be created, a fallback via `add_texture` is used so the window does not disappear.

#### Checks

- The GLES build passes.
- The Vulkan build passes.
- SPIR-V is validated with `spirv-val`.
- A separate `vulkan-test-v2` checks the push constants/storage buffer split and active/backdrop selection.
- The user verified Vulkan decorations and shade on an AMD Radeon 860M / RADV.

### Intentionally left AS IS

The remaining effects from the original pixdecor are not being ported to Vulkan within the current scope:

- smoke/ink;
- clouds, halftone, pattern, lava, hex, zebra;
- neural network, hexagon maze, raymarched truchet;
- neon pattern/rings, deco;
- rounded-corner and beveled-glass overlays.

Reasons:

- these effects do not support fractional scale to begin with;
- some of them hard-code `scale = 1.0`;
- porting them would require a separate rework of scaling, damage, and animation;
- the GTK theme was originally developed with fractional scale in mind and is the main focus of this fork.

In Vulkan, non-ported effects are skipped. In GLES, they retain their original behavior.

### Known limitations

- GTK compute waits synchronously on a fence before presenting the texture.
- The current `ShaderParams` is 208 bytes, and the shadow storage buffer is 288 bytes.
- A possible future refactor for devices with `maxPushConstantsSize = 128` has not been implemented yet.
- GTK compute does not yet have a Vulkan fragment fallback for the case where a compute queue or storage image is unavailable.
- Other effects still do not support fractional scale.

### Possible next steps

1. Move the GTK theme active/backdrop parameters to the storage buffer to reduce push constants to 96 bytes.
2. Vulkan fragment fallback for the GTK theme.
3. Asynchronous compute synchronization via semaphores instead of fence waiting.
4. Port the remaining effects separately only when there is a concrete need.

---

## <a id="russian"></a>Русский

Дата фиксации: **2026-11-27**

### Текущая цель

Интеграция Vulkan в pixdecor рядом с существующим GLES-рендерером. Wayfire выбирает рендерер при запуске, поэтому плагин поддерживает два независимых пути:

- Wayfire с GLES — существующая реализация;
- Wayfire с Vulkan — новая реализация для GTK theme и shade.

Переключения рендерера на лету нет.

### Реализовано

#### Сборка

- Vulkan-путь опционален и включается только для Vulkan-enabled Wayfire.
- LTO включён через Meson `b_lto=true` (`-flto` для GCC/Clang).
- SPIR-V генерируется из GLSL во время сборки через `glslangValidator`.
- GLES-сборка не требует Vulkan и продолжает собираться против Wayfire 0.11.
- Vulkan-сборка проверена против локального Wayfire 0.12 с `wlroots-vkfx`.

#### Архитектура backend-ов

- `simple_decoration_node_t` владеет общим `decoration_backend_t` и выбирает реализацию один раз.
- `gles_backend_t` содержит только GLES-код, `vulkan_backend_t` — только Vulkan.
- Заголовок, кнопки и плоский фон используют renderer-neutral API.
- Cairo-текст использует grayscale antialiasing и bilinear filtering для одинакового отображения в GLES и Vulkan.
- GLES- и Vulkan-отрисовка shade вынесены в отдельные `shade-gles.cpp` и `shade-vulkan.cpp`; `deco-shade.hpp` содержит только общую логику и использует результат `rendered`, `fallback_required` или `inactive` без прямой проверки рендерера.

#### GTK theme

- Compute shader рассчитывает текстуру GTK-декорации.
- Отдельный graphics subpass выводит текстуру в render target Wayfire.
- Основные параметры передаются через push constants.
- Active/backdrop-наборы box-shadow хранятся в storage buffer.
- Заголовок и кнопки используют renderer-neutral `add_texture`.
- Обычный плоский фон использует `add_rect`.

#### Кэширование

- `update_texture` отслеживает необходимость пересчёта.
- `texture_valid` разрешает использование готовой текстуры.
- Кэш инвалидируется при изменении состояния окна, размера, масштаба, темы и эффекта.
- В GLES анимированные smoke/ink effects обновляются каждый кадр.
- Неудачное обновление не маскируется: флаг кэша остаётся невалидным.

#### Shade

- GLES-путь сохраняет двухпроходную схему отрисовки.
- Для Vulkan добавлен отдельный graphics pipeline.
- Сохранены дробные destination-координаты во время анимации.
- Поддерживаются source box, UV transform, transfer function, primaries и luminance multiplier.
- Исходная текстура получается в масштабе `data.target.scale`, поэтому shade поддерживает дробный output scale в обеих ветках.
- Запуск и разворот анимации явно запрашивают `view->damage()`, поэтому native Wayland-приложения не зависят от случайного повреждения поверхности.
- При невозможности создать Vulkan pipeline используется fallback через `add_texture`, чтобы окно не исчезало.

#### Проверки

- GLES-сборка проходит.
- Vulkan-сборка проходит.
- SPIR-V валидируется через `spirv-val`.
- Отдельный `vulkan-test-v2` проверяет разделение push constants/storage buffer и active/backdrop-выбор.
- Пользователем проверены Vulkan-декорации и shade на AMD Radeon 860M / RADV.

### Намеренно оставлено AS IS

Остальные эффекты исходного pixdecor не переносятся в Vulkan в текущем scope:

- smoke/ink;
- clouds, halftone, pattern, lava, hex, zebra;
- neural network, hexagon maze, raymarched truchet;
- neon pattern/rings, deco;
- rounded-corner и beveled-glass overlays.

Причины:

- эти эффекты изначально не поддерживают дробный масштаб;
- часть из них жёстко использует `scale = 1.0`;
- их перенос потребовал бы отдельной переработки масштабирования, damage и анимации;
- GTK theme изначально разрабатывался с учётом дробного scale и является основным направлением fork.

Во Vulkan неперенесённые эффекты пропускаются. В GLES они сохраняют исходное поведение.

### Известные ограничения

- GTK compute использует синхронное ожидание fence перед выводом текстуры.
- Текущий `ShaderParams` занимает 208 байт, а shadow storage buffer — 288 байт.
- Возможный будущий рефакторинг для устройств с `maxPushConstantsSize = 128` ещё не выполнен.
- Для GTK compute пока нет Vulkan fragment fallback на случай отсутствия compute queue или storage image.
- Другие эффекты по-прежнему не поддерживают дробный масштаб.

### Следующие возможные шаги

1. Перенос active/backdrop-параметров GTK theme в storage buffer для сокращения push constants до 96 байт.
2. Vulkan fragment fallback для GTK theme.
3. Асинхронная синхронизация compute через semaphores вместо ожидания fence.
4. Отдельный перенос остальных эффектов только при наличии конкретной потребности.
