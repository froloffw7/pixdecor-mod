# Разделение GPU-кода pixdecor при интеграции Vulkan

По **п. 3 плана** — разделению рендера `pixdecor` по активному бэкенду Wayfire — код разделён не просто на файлы, а по ответственности. Это позволяет сохранить стабильный GLES-путь и добавлять Vulkan-функциональность без переписывания всего плагина.

## 1. Почему вообще нужно разделение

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

## 2. Схема разделения кода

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

### `deco-surface.cpp` — организация рендера

Отвечает за:

- геометрию декорации;
- масштаб вывода;
- активное/неактивное окно;
- порядок отрисовки фона, заголовка и кнопок;
- выбор GLES/Vulkan-ветки через `wf::get_core().is_vulkan()`.

Здесь нет Vulkan API и нет шейдерного кода. Это общий «дирижёр» рендера.

Такое разделение позволяет одинаково рассчитывать геометрию окна независимо от рендерера.

---

### `shader_t` — фасад над GPU-бэкендами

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

### `deco-vulkan.cpp` — Vulkan-инфраструктура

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

### `decoration.glsl` — чистая математика декорации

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

### `gtk-compute.comp` — compute-точка входа

Этот шейдер:

1. Получает координаты пикселя.
2. Берёт основные параметры из push constants.
3. Выбирает active/backdrop-набор теней из storage buffer.
4. Вызывает функцию из `decoration.glsl`.
5. Записывает результат в `VkImage`.

Он не занимается выводом на экран — только вычисляет текстуру.

---

### `present.vert` и `present.frag` — вывод результата

Compute shader не может напрямую рисовать в framebuffer Wayfire. Поэтому нужен второй, graphics pipeline:

- vertex shader строит прямоугольник декорации;
- fragment shader выбирает вычисленную текстуру;
- выполняется sRGB → linear;
- применяется alpha;
- результат выводится в текущий render target Wayfire.

**Зачем два shader module:** compute и graphics — разные типы Vulkan pipelines. Их нельзя объединить в один pipeline.

---

## 3. Почему compute выполняется отдельным command buffer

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

## 4. Почему параметры разделены на push constants и storage buffer

### Push constants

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

### Storage buffer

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

**Зачем:** Vulkan гарантирует лишь небольшой лимит push constants. Массивы переменного размера и active/backdrop-данные логичнее хранить в storage buffer.

---

## 5. Почему нужен `shader-params.hpp`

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

## 6. Почему заголовок и кнопки остались renderer-neutral

Заголовок и кнопки создаются через Cairo, а затем превращаются в `wlr_texture`.

Для их вывода во Vulkan используется:

```cpp
data.pass->add_texture(...);
```

Этот API работает независимо от рендерера.

**Зачем:** нет смысла переносить текст, иконки и PNG-текстуры в compute shader. Compute нужен прежде всего для процедурной GTK-геометрии: рамок, теней, градиентов и скруглений.

---

## 7. Почему Vulkan-код опционален при сборке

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

## 8. Границы первой Vulkan-версии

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

## 9. Кэширование текстуры декорации

Чтобы compute не пересчитывал неизменённую текстуру, используются два уровня состояния.

### `update_texture` в `simple_decoration_node_t`

Флаг означает, что входные данные декорации изменились и текстуру нужно пересчитать.

Он выставляется при:

- изменении active/backdrop состояния;
- изменении размера;
- изменении output scale;
- maximized/tiled/fullscreen переходах;
- изменении темы через `recreate_frame()`;
- смене эффекта через `effect_changed()`.

После успешного обновления флаг сбрасывается. Для smoke/ink и явно анимированных эффектов он остаётся установленным.

### `texture_valid` в `shader_t`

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

## 10. Vulkan-перенос shade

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

GLES-путь остаётся прежним. Новый Vulkan-путь не требует compute queue, storage image или отдельного offscreen image.
