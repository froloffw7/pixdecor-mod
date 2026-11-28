# pixdecor-mod plugin

[English](#english) · [Русский](#russian)

## <a id="english"></a>pixdecor GPU Code Separation with Vulkan Integration

The split of `pixdecor` rendering by Wayfire's active backend is not merely a split into files, but a split by responsibility. This keeps the GLES path stable and allows Vulkan functionality to be added without rewriting the entire plugin.

### 1. Why separation is needed at all

Wayfire selects the renderer once at startup:

```text
WLR_RENDERER=gles2   → Wayfire runs through OpenGL ES
WLR_RENDERER=vulkan  → Wayfire runs through Vulkan
```

A plugin cannot simply “enable Vulkan” inside an already-running GLES Wayfire, or call GLES functions inside Vulkan Wayfire. Therefore, `pixdecor` must adapt to the renderer that has already been selected.

In addition, Vulkan has two distinct work stages:

1. **Compute** — calculate the decoration pixels and write them to a texture.
2. **Graphics** — output that texture to Wayfire's current buffer.

This is analogous to the existing GLES scheme:

```text
GLSL compute → GL texture → textured rectangle
```

In Vulkan, this is:

```text
Compute shader → VkImage → Graphics shader → Wayfire render target
```

---

### 2. Code separation scheme

```text
simple_decoration_node_t / deco-surface.cpp
    │
    │ owns std::unique_ptr<decoration_backend_t>
    ▼
decoration_backend_t / deco-backend.hpp
    │
    ├─ gles_backend_t / gles-backend.cpp
    │      └─ glDispatchCompute + GL texture
    │
    └─ vulkan_backend_t / vulkan-backend.cpp
           ├─ Compute pipeline
           │      └─ gtk-compute.comp
           │             └─ decoration.glsl
           │
           └─ Graphics pipeline
                  └─ present.vert + present.frag
```

#### `deco-surface.cpp` — render orchestration

It is responsible for:

- decoration geometry;
- output scale;
- active/inactive window state;
- the drawing order of the background, titlebar, and buttons;
- selecting the GLES/Vulkan branch via `wf::get_core().is_vulkan()`.

There is no Vulkan API or shader code here. This is the common render “conductor.”

This separation allows window geometry to be calculated in the same way regardless of the renderer.

---

#### `decoration_backend_t` — common backend interface

`simple_decoration_node_t` owns a `std::unique_ptr<decoration_backend_t>` and selects the concrete implementation once:

```cpp
backend->update_gtk(...);
backend->update_effects(...);
backend->render(...);
backend->effect_changed();
```

The interface is implemented by:

- `gles_backend_t` — GL programs, textures, uniforms, and `glDispatchCompute`;
- `vulkan_backend_t` — Vulkan compute and presentation resources.

The GLES backend contains no Vulkan code, and the Vulkan backend contains no GLES code. Backend-specific validity state, such as `texture_valid`, also stays inside the corresponding backend.

**Why:** the node coordinates backend policy without knowing either rendering API.

---

#### `vulkan-backend.cpp` — Vulkan infrastructure

This module is responsible for resources that are unavailable to ordinary shader code:

- `VkDevice`, `VkQueue`;
- command pool and command buffer;
- compute pipeline;
- descriptor set layout and descriptor pool;
- offscreen `VkImage`;
- `VkImageView` and sampler;
- storage buffer;
- fence;
- graphics pipeline for outputting the result.

The conversion of theme data into structures passed to the GPU is also performed here.

**Why a separate C++ module:** the Vulkan API requires explicit resource lifetime management. If this code were located directly in `deco-surface.cpp`, scene logic would be tightly coupled to low-level Vulkan objects.

---

#### `decoration.glsl` — pure decoration math

It contains Vulkan-side decoration math helpers that do not use Vulkan API objects. The GLES equivalent remains in `shader_gtk_overlay.h`:

- SDF of a rounded rectangle;
- titlebar gradient;
- borders;
- shadows;
- antialiasing;
- composition of alpha layers;
- Bayer dithering.

There is no:

- `VkImage`;
- descriptor sets;
- command buffers;
- Wayfire API.

**Why:** within the Vulkan path, the same math can be reused by another entry point, e.g. a fragment fallback; for now it is called by the compute shader.

---

#### `gtk-compute.comp` — Vulkan compute entry point

This shader:

1. Receives the pixel coordinates.
2. Takes the main parameters from push constants.
3. Selects the active/backdrop shadow set from the storage buffer.
4. Calls a function from `decoration.glsl`.
5. Writes the result to `VkImage`.

It does not handle screen output — it only calculates the texture.

---

#### `present.vert` and `present.frag` — presenting the result

A compute shader cannot draw directly into Wayfire's framebuffer. Therefore, a second graphics pipeline is needed:

- the vertex shader constructs the decoration rectangle;
- the fragment shader selects the calculated texture;
- sRGB → linear is performed;
- alpha is applied;
- the result is output to Wayfire's current render target.

**Why two shader modules:** compute and graphics are different types of Vulkan pipelines. They cannot be combined into one pipeline.

---

### 3. Why compute runs in a separate command buffer

Wayfire provides `custom_vulkan_subpass()`, but its command buffer is already inside the active render pass.

Inside a render pass, graphics commands such as `vkCmdDraw` can be executed, but `vkCmdDispatch` **cannot** be called. Therefore, the scheme is:

```text
Dedicated command buffer
    ├─ barrier
    ├─ vkCmdDispatch
    ├─ barrier
    └─ submit + fence wait

Wayfire custom_vulkan_subpass
    ├─ bind graphics pipeline
    ├─ sampled image
    └─ vkCmdDraw
```

The fence guarantees that compute has finished before a sampled read of the texture is attempted.

This is a safe solution for the first version. In the future, it can be optimized using semaphores and multiple frames in flight.

---

### 4. Why parameters are split between push constants and a storage buffer

#### Push constants

A small block of data that is updated quickly for each dispatch:

```text
ShaderParams — 208 bytes (within the 256-byte budget)
```

It contains:

- texture dimensions;
- scale;
- colors;
- borders;
- radii;
- gradient;
- `is_active`.

#### Storage buffer

The shadow array is too large for push constants:

```text
ShadowBuffer — 288 bytes
```

It contains two sets:

```text
sets[0] — active
sets[1] — backdrop
```

Each set contains:

```text
shadow_geom[4]   — 64 bytes
shadow_color[4]  — 64 bytes
count            — 4 bytes
padding          — 12 bytes
```

Total: 144 bytes per set.

The shader selects a set:

```glsl
ShadowSet selected =
    push.params.is_active
        ? shadow_data.sets[0]
        : shadow_data.sets[1];
```

**Why:** Vulkan guarantees 128 or 256 bytes depending on version; this path targets the 256-byte limit. Shadow arrays and active/backdrop data are more logically stored in a storage buffer.

---

### 5. Why `shader-params.hpp` is needed

This is a CPU mirror of the GLSL structures.

GLSL uses `std430`, while C++ has its own alignment rules. Without explicit control, the GPU may read fields at offsets different from those used by C++ when writing the data.

Therefore, the following are used:

- `alignas(16)`;
- `uint32_t is_active` instead of a C++ `bool`;
- `static_assert(sizeof(...))`.

For example:

```cpp
static_assert(sizeof(ShaderParams) == 208);
static_assert(sizeof(ShadowBuffer) == 288);
```

This catches ABI errors at build time. A possible future compaction down to 96 bytes is described in [project-status.md](project-status.md).

---

### 6. Why the titlebar and buttons remain renderer-neutral

The titlebar and buttons are created with Cairo and then converted into `wlr_texture`.

Both GLES and Vulkan output them through the renderer-neutral API:

```cpp
data.pass->add_texture(...);
```

This API works independently of the renderer. Cairo text uses grayscale antialiasing, and title/button textures explicitly use bilinear filtering to match the former GLES path.

**Why:** there is no reason to move text, icons, and PNG textures into a compute shader. Compute is needed primarily for procedural GTK geometry: borders, shadows, gradients, and rounded corners.

---

### 7. Why Vulkan code is optional at build time

Meson checks:

```text
WF_HAS_VULKANFX
```

If Wayfire is built without Vulkan, the `vulkan-backend.cpp` and `shade-vulkan.cpp` files are not compiled at all, and the Vulkan shaders are not generated.

SPIR-V is generated from GLSL at build time using `glslangValidator` and embedded in the plugin. Meson also builds the plugin with LTO enabled (`b_lto=true`).

**Why:**

- the GLES build does not require Vulkan;
- older Wayfire versions remain supported;
- the driver does not compile GLSL at startup;
- the ABI and shaders are checked at build time.

---

### 8. Limits of the first Vulkan version

Currently implemented:

- GTK background via compute;
- active/backdrop box-shadow;
- output via graphics subpass;
- titlebar and buttons via the renderer-neutral API;
- a regular flat background via `add_rect`;
- shade via a separate Vulkan graphics pipeline.

Still GLES-only:

- smoke/ink and the remaining effects;
- rounded-corner and beveled-glass overlays.

In Vulkan, they are skipped for now to avoid making the first port too risky.

Important fallback nuance: if Wayfire is running with GLES, the old GLES path is used. If Wayfire is already running with Vulkan, the plugin cannot switch it to GLES. Therefore, the next possible module could be a **Vulkan fragment fallback** that uses the same `decoration.glsl`, but without compute.

---

### 9. Decoration texture caching

To prevent compute from recalculating an unchanged texture, two levels of state are used.

#### `update_texture` in `simple_decoration_node_t`

The flag means that the decoration input data has changed and the texture must be recalculated.

It is set when:

- the active/backdrop state changes;
- the size changes;
- the output scale changes;
- there are maximized/tiled/fullscreen transitions;
- the theme changes via `recreate_frame()`;
- the effect changes via `effect_changed()`.

After a successful update, the flag is reset. In GLES, it remains set for smoke/ink and explicitly animated effects.

#### `texture_valid` in `gles_backend_t`

The flag means that the finished texture is valid and can be presented. The Vulkan backend uses `image_initialized` for the same purpose.

It differs from `update_texture`:

- `update_texture` is responsible for recalculation;
- `texture_valid` is responsible for permission to use the result.

This makes it possible to skip compute but still present the cached texture on damage:

```text
update_texture == false
    ↓
compute is skipped
    ↓
texture_valid == true
    ↓
the finished texture is presented
```

If the update fails, `texture_valid` is reset, while `update_texture` remains set for another attempt in the next frame.

---

### 10. Vulkan port of shade

Shade retains the common transformer and animation but uses a separate Vulkan graphics pipeline:

```text
get_texture() → shade.vert + shade.frag → two scissored passes
```

GLES rendering is isolated in `shade-gles.cpp`, while `shade-vulkan.cpp` creates the Vulkan pipeline once and stores it in `vulkan_render_state_t`. The Vulkan helper returns `rendered`, `fallback_required`, or `inactive`, so `deco-shade.hpp` contains only common geometry, animation, and renderer dispatch. For each frame:

1. A single texture of the transformed window is obtained at `data.target.scale`, so fractional output scale is supported.
2. Bilinear filtering is enabled.
3. A descriptor set and specialization constants pass the source box, texture transform, transfer function, and primaries.
4. Push constants contain MVP, UV scale/offset, alpha, and the luminance multiplier.
5. The window body is drawn with a fractional vertical offset and body clip.
6. The top strip is drawn without an offset and with titlebar clip.

Fractional destination coordinates are preserved in the vertex shader, so the animation is not rounded to an integer `wlr_box`, unlike the `add_texture()` path.

The GLES path retains its two-pass structure; only the source texture scale has changed. Starting or reversing the animation explicitly requests `view->damage()` so native Wayland clients always enter the repaint chain. The new Vulkan path does not require a compute queue, storage image, or separate offscreen image.

---

## <a id="russian"></a>Разделение GPU-кода pixdecor при интеграции Vulkan

Разделение рендера `pixdecor` по активному бэкенду Wayfire — это не просто разделение на файлы, а разделение по ответственности. Это позволяет сохранить стабильный GLES-путь и добавлять Vulkan-функциональность без переписывания всего плагина.

### 1. Почему вообще нужно разделение

Wayfire выбирает рендерер один раз при запуске:

```text
WLR_RENDERER=gles2   → Wayfire работает через OpenGL ES
WLR_RENDERER=vulkan  → Wayfire работает через Vulkan
```

Плагин не может внутри уже запущенного GLES Wayfire просто «включить Vulkan», а внутри Vulkan Wayfire — вызвать GLES-функции. Поэтому `pixdecor` должен подстраиваться под уже выбранный рендерер.

Кроме того, во Vulkan есть две разные стадии работы:

1. **Compute** — вычислить пиксели декорации и записать их в текстуру.
2. **Graphics** — вывести эту текстуру в текущий буфер Wayfire.

Это аналогично существующей GLES-схеме:

```text
GLSL compute → GL-текстура → текстурированный прямоугольник
```

Во Vulkan это:

```text
Compute shader → VkImage → Graphics shader → render target Wayfire
```

---

### 2. Схема разделения кода

```text
simple_decoration_node_t / deco-surface.cpp
    │
    │ владеет std::unique_ptr<decoration_backend_t>
    ▼
decoration_backend_t / deco-backend.hpp
    │
    ├─ gles_backend_t / gles-backend.cpp
    │      └─ glDispatchCompute + GL-текстура
    │
    └─ vulkan_backend_t / vulkan-backend.cpp
           ├─ Compute pipeline
           │      └─ gtk-compute.comp
           │             └─ decoration.glsl
           │
           └─ Graphics pipeline
                  └─ present.vert + present.frag
```

#### `deco-surface.cpp` — оркестрация рендера

Отвечает за:

- геометрию декорации;
- масштаб вывода;
- активное/неактивное окно;
- порядок отрисовки фона, заголовка и кнопок;
- выбор GLES/Vulkan-ветки через `wf::get_core().is_vulkan()`.

Здесь нет Vulkan API и нет шейдерного кода. Это общий «дирижёр» рендера.

Такое разделение позволяет одинаково рассчитывать геометрию окна независимо от рендерера.

---

#### `decoration_backend_t` — общий интерфейс бэкендов

`simple_decoration_node_t` владеет `std::unique_ptr<decoration_backend_t>` и один раз выбирает конкретную реализацию:

```cpp
backend->update_gtk(...);
backend->update_effects(...);
backend->render(...);
backend->effect_changed();
```

Интерфейс реализуют:

- `gles_backend_t` — GL-программы, текстуры, uniforms и `glDispatchCompute`;
- `vulkan_backend_t` — ресурсы Vulkan compute и presentation.

GLES-бэкенд не содержит Vulkan-кода, а Vulkan-бэкенд — GLES-кода. Состояние корректности ресурсов, например `texture_valid`, также остаётся внутри соответствующего бэкенда.

**Зачем:** node управляет выбором бэкенда, не зная ни один из графических API.

---

#### `vulkan-backend.cpp` — Vulkan-инфраструктура

Этот модуль отвечает за ресурсы, которые недоступны обычному шейдерному коду:

- `VkDevice`, `VkQueue`;
- command pool и command buffer;
- compute pipeline;
- descriptor set layout и descriptor pool;
- offscreen `VkImage`;
- `VkImageView` и sampler;
- storage buffer;
- fence;
- graphics pipeline для вывода результата.

Здесь же выполняется преобразование данных темы в структуры, передаваемые GPU.

**Зачем отдельный C++-модуль:** Vulkan API требует явного управления временем жизни ресурсов. Если бы этот код находился непосредственно в `deco-surface.cpp`, scene-логика была бы тесно связана с низкоуровневыми Vulkan-объектами.

---

#### `decoration.glsl` — чистая математика декорации

Содержит только математику декорации для Vulkan-стороны, не использующую объекты Vulkan API. GLES-эквивалент остаётся в `shader_gtk_overlay.h`:

- SDF скруглённого прямоугольника;
- градиент titlebar;
- рамки;
- тени;
- антиалиасинг;
- композицию alpha-слоёв;
- Bayer dithering.

Здесь нет:

- `VkImage`;
- descriptor sets;
- command buffers;
- Wayfire API.

**Зачем:** внутри Vulkan-пути ту же математику можно переиспользовать в другой точке входа, например fragment fallback; сейчас её вызывает compute shader.

---

#### `gtk-compute.comp` — compute-точка входа Vulkan

Этот шейдер:

1. Получает координаты пикселя.
2. Берёт основные параметры из push constants.
3. Выбирает active/backdrop-набор теней из storage buffer.
4. Вызывает функцию из `decoration.glsl`.
5. Записывает результат в `VkImage`.

Он не занимается выводом на экран — только вычисляет текстуру.

---

#### `present.vert` и `present.frag` — вывод результата

Compute shader не может напрямую рисовать в framebuffer Wayfire. Поэтому для вывода результата нужен отдельный graphics pipeline:

- vertex shader строит прямоугольник декорации;
- fragment shader выбирает вычисленную текстуру;
- выполняется sRGB → linear;
- применяется alpha;
- результат выводится в текущий render target Wayfire.

**Зачем два shader module:** compute и graphics — разные типы Vulkan pipelines. Их нельзя объединить в один pipeline.

---

### 3. Почему compute выполняется отдельным command buffer

Wayfire предоставляет `custom_vulkan_subpass()`, но его command buffer уже находится внутри активного render pass.

Внутри render pass можно выполнять graphics-команды, например `vkCmdDraw`, но **нельзя** вызывать `vkCmdDispatch`. Поэтому схема такая:

```text
Собственный command buffer
    ├─ barrier
    ├─ vkCmdDispatch
    ├─ barrier
    └─ submit + fence wait

Wayfire custom_vulkan_subpass
    ├─ bind graphics pipeline
    ├─ sampled image
    └─ vkCmdDraw
```

Fence гарантирует, что compute завершился до попытки sampled-чтения текстуры.

Это безопасное решение для первой версии. В дальнейшем его можно оптимизировать через semaphores и несколько кадров в полёте.

---

### 4. Почему параметры разделены на push constants и storage buffer

#### Push constants

Небольшой блок данных, который быстро обновляется для каждого dispatch:

```text
ShaderParams — 208 байт (в лимите 256 байт)
```

Содержит:

- размеры текстуры;
- масштаб;
- цвета;
- рамки;
- радиусы;
- градиент;
- `is_active`.

#### Storage buffer

Массив теней слишком велик для push constants:

```text
ShadowBuffer — 288 байт
```

В нём два набора:

```text
sets[0] — active
sets[1] — backdrop
```

Каждый набор содержит:

```text
shadow_geom[4]   — 64 байта
shadow_color[4]  — 64 байта
count            — 4 байта
padding          — 12 байт
```

Итого 144 байта на набор.

Shader выбирает набор:

```glsl
ShadowSet selected =
    push.params.is_active
        ? shadow_data.sets[0]
        : shadow_data.sets[1];
```

**Зачем:** Vulkan гарантирует 128 или 256 байт в зависимости от версии; этот путь ориентирован на лимит 256 байт. Массивы теней и active/backdrop-данные логичнее хранить в storage buffer.

---

### 5. Почему нужен `shader-params.hpp`

Это CPU-зеркало GLSL-структур.

GLSL использует `std430`, а C++ — свои правила выравнивания. Без явного контроля можно получить ситуацию, когда GPU читает поля не по тем смещениям, которые записал C++.

Поэтому используются:

- `alignas(16)`;
- `uint32_t is_active` вместо C++ `bool`;
- `static_assert(sizeof(...))`.

Например:

```cpp
static_assert(sizeof(ShaderParams) == 208);
static_assert(sizeof(ShadowBuffer) == 288);
```

Это ловит ошибки ABI ещё во время сборки. Возможное будущее уплотнение до 96 байт описано в [project-status.md](project-status.md).

---

### 6. Почему заголовок и кнопки остались renderer-neutral

Заголовок и кнопки создаются через Cairo, а затем превращаются в `wlr_texture`.

И GLES, и Vulkan выводят их через renderer-neutral API:

```cpp
data.pass->add_texture(...);
```

Этот API работает независимо от рендерера. Cairo-текст использует grayscale antialiasing, а текстуры заголовка и кнопок принудительно используют bilinear filtering, как и прежний GLES-путь.

**Зачем:** нет смысла переносить текст, иконки и PNG-текстуры в compute shader. Compute нужен прежде всего для процедурной GTK-геометрии: рамок, теней, градиентов и скруглений.

---

### 7. Почему Vulkan-код опционален при сборке

Meson проверяет:

```text
WF_HAS_VULKANFX
```

Если Wayfire собран без Vulkan, файлы `vulkan-backend.cpp` и `shade-vulkan.cpp` вообще не компилируются, а Vulkan-шейдеры не генерируются.

SPIR-V создаётся из GLSL во время сборки через `glslangValidator` и встраивается в плагин. Meson также собирает плагин с LTO (`b_lto=true`).

**Зачем:**

- GLES-сборка не требует Vulkan;
- старые Wayfire продолжают поддерживаться;
- драйвер не компилирует GLSL во время запуска;
- ABI и шейдеры проверяются на этапе сборки.

---

### 8. Границы первой Vulkan-версии

Сейчас реализованы:

- GTK-фон через compute;
- active/backdrop box-shadow;
- вывод через graphics subpass;
- заголовок и кнопки через renderer-neutral API;
- обычный плоский фон через `add_rect`;
- shade через отдельный Vulkan graphics pipeline.

Остаются GLES-only:

- smoke/ink и остальные эффекты;
- rounded-corner и beveled-glass overlays.

Во Vulkan они пока пропускаются, чтобы не делать первый перенос слишком рискованным.

Важный нюанс fallback: если Wayfire запущен с GLES, используется старый GLES-путь. Если Wayfire уже запущен с Vulkan, переключить его на GLES внутри плагина нельзя. Поэтому следующим возможным модулем может стать **Vulkan fragment fallback**, использующий тот же `decoration.glsl`, но без compute.

---

### 9. Кэширование текстуры декорации

Чтобы compute не пересчитывал неизменённую текстуру, используются два уровня состояния.

#### `update_texture` в `simple_decoration_node_t`

Флаг означает, что входные данные декорации изменились и текстуру нужно пересчитать.

Он выставляется при:

- изменении active/backdrop состояния;
- изменении размера;
- изменении output scale;
- maximized/tiled/fullscreen переходах;
- изменении темы через `recreate_frame()`;
- смене эффекта через `effect_changed()`.

После успешного обновления флаг сбрасывается. В GLES для smoke/ink и явно анимированных эффектов он остаётся установленным.

#### `texture_valid` в `gles_backend_t`

Флаг означает, что готовая текстура корректна и может быть выведена. Во Vulkan-бэкенде ту же роль выполняет `image_initialized`.

Он отличается от `update_texture`:

- `update_texture` отвечает за пересчёт;
- `texture_valid` отвечает за право использовать результат.

Это позволяет пропустить compute, но всё равно вывести кэшированную текстуру при damage:

```text
update_texture == false
    ↓
compute не выполняется
    ↓
texture_valid == true
    ↓
готовая текстура выводится
```

Если обновление завершилось ошибкой, `texture_valid` сбрасывается, а `update_texture` остаётся установленным для повторной попытки в следующем кадре.

---

### 10. Vulkan-перенос shade

Shade сохраняет общий transformer и анимацию, но использует отдельный Vulkan graphics pipeline:

```text
get_texture() → shade.vert + shade.frag → два scissored-прохода
```

GLES-отрисовка вынесена в `shade-gles.cpp`, а модуль `shade-vulkan.cpp` создаёт Vulkan pipeline один раз и хранит его в `vulkan_render_state_t`. Vulkan-helper возвращает `rendered`, `fallback_required` или `inactive`, поэтому `deco-shade.hpp` содержит только общую геометрию, анимацию и выбор renderer. Для каждого кадра:

1. Получается одна текстура трансформированного окна в масштабе `data.target.scale`, поэтому поддерживается дробный output scale.
2. Включается bilinear filtering.
3. Через descriptor set и specialization constants передаются source box, texture transform, transfer function и primaries.
4. Push constants содержат MVP, UV scale/offset, alpha и luminance multiplier.
5. Тело окна рисуется с дробным вертикальным сдвигом и body clip.
6. Верхняя полоса рисуется без сдвига и titlebar clip.

Дробные destination-координаты сохраняются в vertex shader, поэтому анимация не округляется до целого `wlr_box`, как в варианте с `add_texture()`.

GLES-путь сохраняет двухпроходную схему; изменился только масштаб исходной текстуры. Запуск и разворот анимации явно запрашивают `view->damage()`, чтобы native Wayland-приложения всегда попадали в цикл перерисовки. Новый Vulkan-путь не требует compute queue, storage image или отдельного offscreen image.
