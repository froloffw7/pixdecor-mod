# Разделение GPU-кода pixdecor при интеграции Vulkan

## <a id="russian"></a>Разделение GPU-кода pixdecor при интеграции Vulkan · [English](#english) · **[Русский](#russian)**

По **п. 3 плана** — разделению рендера `pixdecor` по активному бэкенду Wayfire — код разделён не просто на файлы, а по ответственности. Это позволяет сохранить стабильный GLES-путь и добавлять Vulkan-функциональность без переписывания всего плагина.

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
deco-surface.cpp
    │
    │ определяет геометрию окна, масштаб, активность
    ▼
shader_t / deco-shader.cpp
    │
    ├─ Wayfire использует GLES
    │      └─ старый GLES-код: glDispatchCompute + GL-текстура
    │
    └─ Wayfire использует Vulkan
           └─ vulkan_backend_t / deco-vulkan.cpp
                  │
                  ├─ Compute pipeline
                  │      └─ gtk-compute.comp
                  │             └─ decoration.glsl
                  │
                  └─ Graphics pipeline
                         └─ present.vert + present.frag
```

#### `deco-surface.cpp` — организация рендера

Отвечает за:

- геометрию декорации;
- масштаб вывода;
- активное/неактивное окно;
- порядок отрисовки фона, заголовка и кнопок;
- выбор GLES/Vulkan-ветки через `wf::get_core().is_vulkan()`.

Здесь нет Vulkan API и нет шейдерного кода. Это общий «дирижёр» рендера.

Такое разделение позволяет одинаково рассчитывать геометрию окна независимо от рендерера.

---

#### `shader_t` — фасад над GPU-бэкендами

`shader_t` остаётся единой точкой входа для остального плагина:

```cpp
shader.update_gtk(...);
shader.render(...);
```

Внутри он выбирает реализацию:

- GLES — существующий код;
- Vulkan — `vulkan_backend_t`.

При запуске с Vulkan `shader_t` больше не компилирует GLES-программы и не создаёт GL-текстуры. При запуске с GLES Vulkan-ресурсы не создаются.

**Зачем:** минимизировать изменения в остальном плагине и сохранить GLES как работающий fallback.

---

#### `deco-vulkan.cpp` — Vulkan-инфраструктура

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

Содержит только функции, не зависящие от способа запуска:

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

**Зачем:** одна и та же визуальная логика может использоваться разными точками входа. Сейчас её вызывает compute shader, но в будущем её можно переиспользовать для fragment fallback.

---

#### `gtk-compute.comp` — compute-точка входа

Этот шейдер:

1. Получает координаты пикселя.
2. Берёт основные параметры из push constants.
3. Выбирает active/backdrop-набор теней из storage buffer.
4. Вызывает функцию из `decoration.glsl`.
5. Записывает результат в `VkImage`.

Он не занимается выводом на экран — только вычисляет текстуру.

---

#### `present.vert` и `present.frag` — вывод результата

Compute shader не может напрямую рисовать в framebuffer Wayfire. Поэтому нужен второй, graphics pipeline:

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
ShaderParams — 208 байт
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

**Зачем:** Vulkan гарантирует лишь небольшой лимит push constants. Массивы теней и active/backdrop-данные логичнее хранить в storage buffer.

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

Это ловит ошибки ABI ещё во время сборки.

---

### 6. Почему заголовок и кнопки остались renderer-neutral

Заголовок и кнопки создаются через Cairo, а затем превращаются в `wlr_texture`.

Для их вывода во Vulkan используется:

```cpp
data.pass->add_texture(...);
```

Этот API работает независимо от рендерера.

**Зачем:** нет смысла переносить текст, иконки и PNG-текстуры в compute shader. Compute нужен прежде всего для процедурной GTK-геометрии: рамок, теней, градиентов и скруглений.

---

### 7. Почему Vulkan-код опционален при сборке

Meson проверяет:

```text
WF_HAS_VULKANFX
```

Если Wayfire собран без Vulkan, файлы `deco-vulkan.cpp` вообще не компилируются, а шейдеры не генерируются.

SPIR-V создаётся из GLSL во время сборки через `glslangValidator` и встраивается в плагин.

**Зачем:**

- LTO включён через Meson `b_lto=true`;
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

#### `texture_valid` в `shader_t`

Флаг означает, что готовая текстура корректна и может быть выведена.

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

Модуль `shade-vulkan.cpp` создаёт pipeline один раз и хранит его в `vulkan_render_state_t`. Для каждого кадра:

1. Получается одна текстура трансформированного окна в масштабе `data.target.scale`, поэтому поддерживается дробный output scale.
2. Включается bilinear filtering.
3. Через descriptor set и specialization constants передаются source box, texture transform, transfer function и primaries.
4. Push constants содержат MVP, UV scale/offset, alpha и luminance multiplier.
5. Тело окна рисуется с дробным вертикальным сдвигом и body clip.
6. Верхняя полоса рисуется без сдвига и titlebar clip.

Дробные destination-координаты сохраняются в vertex shader, поэтому анимация не округляется до целого `wlr_box`, как в варианте с `add_texture()`.

GLES-путь сохраняет двухпроходную схему; изменился только масштаб исходной текстуры. Новый Vulkan-путь не требует compute queue, storage image или отдельного offscreen image.

---

## <a id="english"></a>pixdecor GPU Code Separation with Vulkan Integration · **[English](#english)** · [Русский](#russian)

According to **item 3 of the plan** — splitting `pixdecor` rendering by Wayfire's active backend — the code is separated not merely into files, but by responsibility. This keeps the GLES path stable and allows Vulkan functionality to be added without rewriting the entire plugin.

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
deco-surface.cpp
    │
    │ determines window geometry, scale, and active state
    ▼
shader_t / deco-shader.cpp
    │
    ├─ Wayfire uses GLES
    │      └─ existing GLES code: glDispatchCompute + GL texture
    │
    └─ Wayfire uses Vulkan
           └─ vulkan_backend_t / deco-vulkan.cpp
                  │
                  ├─ Compute pipeline
                  │      └─ gtk-compute.comp
                  │             └─ decoration.glsl
                  │
                  └─ Graphics pipeline
                         └─ present.vert + present.frag
```

#### `deco-surface.cpp` — render organization

It is responsible for:

- decoration geometry;
- output scale;
- active/inactive window state;
- the drawing order of the background, titlebar, and buttons;
- selecting the GLES/Vulkan branch via `wf::get_core().is_vulkan()`.

There is no Vulkan API or shader code here. This is the common render “conductor.”

This separation allows window geometry to be calculated in the same way regardless of the renderer.

---

#### `shader_t` — facade over GPU backends

`shader_t` remains the single entry point for the rest of the plugin:

```cpp
shader.update_gtk(...);
shader.render(...);
```

Internally, it selects the implementation:

- GLES — existing code;
- Vulkan — `vulkan_backend_t`.

When running with Vulkan, `shader_t` no longer compiles GLES programs or creates GL textures. When running with GLES, Vulkan resources are not created.

**Why:** minimize changes in the rest of the plugin and preserve GLES as a working fallback.

---

#### `deco-vulkan.cpp` — Vulkan infrastructure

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

It contains only functions that do not depend on the execution method:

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

**Why:** the same visual logic can be used by different entry points. It is currently called by the compute shader, but in the future it could be reused for a fragment fallback.

---

#### `gtk-compute.comp` — compute entry point

This shader:

1. Receives the pixel coordinates.
2. Takes the main parameters from push constants.
3. Selects the active/backdrop shadow set from the storage buffer.
4. Calls a function from `decoration.glsl`.
5. Writes the result to `VkImage`.

It does not handle screen output — it only calculates the texture.

---

#### `present.vert` and `present.frag` — presenting the result

A compute shader cannot draw directly into Wayfire's framebuffer. Therefore, a second, graphics pipeline is needed:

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
ShaderParams — 208 bytes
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

**Why:** Vulkan guarantees only a small push-constant limit. Shadow arrays and active/backdrop data are more logically stored in a storage buffer.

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

This catches ABI errors at build time.

---

### 6. Why the titlebar and buttons remain renderer-neutral

The titlebar and buttons are created with Cairo and then converted into `wlr_texture`.

To output them in Vulkan, the following is used:

```cpp
data.pass->add_texture(...);
```

This API works independently of the renderer.

**Why:** there is no reason to move text, icons, and PNG textures into a compute shader. Compute is needed primarily for procedural GTK geometry: borders, shadows, gradients, and rounded corners.

---

### 7. Why Vulkan code is optional at build time

Meson checks:

```text
WF_HAS_VULKANFX
```

If Wayfire is built without Vulkan, the `deco-vulkan.cpp` file is not compiled at all, and the shaders are not generated.

SPIR-V is generated from GLSL at build time using `glslangValidator` and embedded in the plugin.

**Why:**

- LTO is enabled via Meson `b_lto=true`;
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

#### `texture_valid` in `shader_t`

The flag means that the finished texture is valid and can be presented.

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

The `shade-vulkan.cpp` module creates the pipeline once and stores it in `vulkan_render_state_t`. For each frame:

1. A single texture of the transformed window is obtained at `data.target.scale`, so fractional output scale is supported.
2. Bilinear filtering is enabled.
3. A descriptor set and specialization constants pass the source box, texture transform, transfer function, and primaries.
4. Push constants contain MVP, UV scale/offset, alpha, and the luminance multiplier.
5. The window body is drawn with a fractional vertical offset and body clip.
6. The top strip is drawn without an offset and with titlebar clip.

Fractional destination coordinates are preserved in the vertex shader, so the animation is not rounded to an integer `wlr_box`, unlike the `add_texture()` path.

The GLES path retains its two-pass structure; only the source texture scale has changed. The new Vulkan path does not require a compute queue, storage image, or separate offscreen image.
