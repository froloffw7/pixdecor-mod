# Состояние проекта pixdecor-mod

Дата фиксации: **2026-11-27**

## Текущая цель

Интеграция Vulkan в pixdecor рядом с существующим GLES-рендерером. Wayfire выбирает рендерер при запуске, поэтому плагин поддерживает два независимых пути:

- Wayfire с GLES — существующая реализация;
- Wayfire с Vulkan — новая реализация для GTK theme и shade.

Переключения рендерера на лету нет.

## Реализовано

### Сборка

- Vulkan-путь опционален и включается только для Vulkan-enabled Wayfire.
- LTO включён через Meson `b_lto=true` (`-flto` для GCC/Clang).
- SPIR-V генерируется из GLSL во время сборки через `glslangValidator`.
- GLES-сборка не требует Vulkan и продолжает собираться против Wayfire 0.11.
- Vulkan-сборка проверена против локального Wayfire 0.12 с `wlroots-vkfx`.

### GTK theme

- Compute shader рассчитывает текстуру GTK-декорации.
- Отдельный graphics subpass выводит текстуру в render target Wayfire.
- Основные параметры передаются через push constants.
- Active/backdrop-наборы box-shadow хранятся в storage buffer.
- Заголовок и кнопки используют renderer-neutral `add_texture`.
- Обычный плоский фон использует `add_rect`.

### Кэширование

- `update_texture` отслеживает необходимость пересчёта.
- `texture_valid` разрешает использование готовой текстуры.
- Кэш инвалидируется при изменении состояния окна, размера, масштаба, темы и эффекта.
- Анимированные smoke/ink effects обновляются каждый кадр.
- Неудачное обновление не маскируется: флаг кэша остаётся невалидным.

### Shade

- GLES-путь сохранён.
- Для Vulkan добавлен отдельный graphics pipeline.
- Сохранены дробные destination-координаты во время анимации.
- Поддерживаются source box, UV transform, transfer function, primaries и luminance multiplier.
- Исходная текстура получается в масштабе `data.target.scale`, поэтому shade поддерживает дробный output scale в обеих ветках.
- При невозможности создать Vulkan pipeline используется fallback через `add_texture`, чтобы окно не исчезало.

### Проверки

- GLES-сборка проходит.
- Vulkan-сборка проходит.
- SPIR-V валидируется через `spirv-val`.
- Отдельный `vulkan-test-v2` проверяет разделение push constants/storage buffer и active/backdrop-выбор.
- Пользователем проверены Vulkan-декорации и shade на AMD Radeon 860M / RADV.

## Намеренно оставлено AS IS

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

## Известные ограничения

- GTK compute использует синхронное ожидание fence перед выводом текстуры.
- Текущий `ShaderParams` занимает 208 байт, а shadow storage buffer — 288 байт.
- Возможный будущий рефакторинг для устройств с `maxPushConstantsSize = 128` ещё не выполнен.
- Для GTK compute пока нет Vulkan fragment fallback на случай отсутствия compute queue или storage image.
- Другие эффекты по-прежнему не поддерживают дробный масштаб.

## Следующие возможные шаги

1. Перенос active/backdrop-параметров GTK theme в storage buffer для сокращения push constants до 96 байт.
2. Vulkan fragment fallback для GTK theme.
3. Асинхронная синхронизация compute через semaphores вместо ожидания fence.
4. Отдельный перенос остальных эффектов только при наличии конкретной потребности.
