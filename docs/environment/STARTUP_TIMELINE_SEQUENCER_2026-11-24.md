# NorthStarCpp — Startup Timeline Sequencer

## Цель и точка интеграции

Предигровая последовательность запускается в **NorthStarCpp Player**, после
создания активного Vulkan/D3D12 Render Provider и до первого кадра сцены.
Она использует родной **engine.ui GPU compositor**, а не отдельное окно,
графическое устройство или процесс.

Конфиг по умолчанию:
`engine/northstarcpp/resources/sharedAssets/ui/startup/logos.json`

Приоритет конфигурации проекта:
`<PROJECT>/assets/ui/startup/logos.json`

Основной код:
`engine/northstarcpp/modules/editor/window_startup_logos.hpp`

Режим `--no-startup-logos` или `NORTHSTARCPP_DISABLE_STARTUP_LOGOS`
отключает заставки для программной диагностики и бенчмарков.

## Архитектура

- **Sequence** — единые monotonic-clock playhead, абсолютное время, данные
  активных клипов, запуск звуковых событий ровно один раз, пропуск,
  глобальный прогресс и завершение до первого игрового кадра.
- **logos[]** — упорядоченный массив 1–64 визуальных клипов.
  Фактическое число определяется размером массива JSON, без count.
- **Crossfade** — входящий клип начинается до завершения предыдущего.
  Оба клипа рендерятся в одном UI-документе и получают уникальные
  entity ID, чтобы не конфликтовали UI handles.
- **Keyframes** — независимые от рендера кривые положения, масштаба
  и прозрачности, вычисляемые в локальном времени клипа;
  `linear`, `smoothstep`, `ease_out_cubic`, `hold`.
- **Tracks (NAC)** — `audio_cues[]` может присутствовать как в корне
  (абсолютные времена), так и внутри отдельного `logos[i]`
  (времена от начала конкретной заставки). Несколько NAC голосов
  могут пересекаться при визуальных переходах.
- **Shaders** — `fade` либо `audio_ripple` выбираются для клипа;
  HLSL / Vulkan SPIR-V используют один ABI и не затрагивают игровую UI.

## Схема JSON, ключевые поля

```json
{
  "version": 1,
  "enabled": true,
  "skippable": true,
  "background_image": "boot/boot.ytd@bootbg",
  "shader_hlsl": "ui/startup/intro.hlsl",
  "shader_spirv": "ui/startup/intro.spv",
  "audio_envelope": "boot/logo.envelope.json",
  "logos": [
    {
      "name": "NORTHSTAR",
      "path": "boot/boot.ytd@bootimg",
      "effect": "audio_ripple",
      "duration_ms": 4300,
      "fade_ms": 420,
      "hide_text": true,
      "keyframes": [
        {"time_ms": 0, "opacity": 0.75, "scale": 1.08},
        {"time_ms": 1940, "opacity": 1.0, "scale": 1.0,
         "easing": "ease_out_cubic"}
      ]
    },
    {
      "name": "RENDERING TECHNOLOGIES",
      "duration_ms": 4000,
      "effect": "fade",
      "keyframes": [
        {"time_ms": 0, "opacity": 0, "offset_y": 20},
        {"time_ms": 450, "opacity": 1, "offset_y": 0,
         "easing": "ease_out_cubic"}
      ]
    },
    {
      "name": "PHYSICS AND SCRIPTING",
      "transition": "crossfade",
      "transition_ms": 650,
      "duration_ms": 4650,
      "effect": "fade",
      "audio_cues": [
        {
          "asset": "boot/logo.nac",
          "track_id": 3942835354,
          "at_ms": 250,
          "duration_ms": 900,
          "fade_in_ms": 60,
          "fade_out_ms": 180,
          "gain": 0.25
        }
      ]
    }
  ],
  "audio_cues": [
    {
      "asset": "boot/logo.nac",
      "track_id": 3942835354,
      "at_ms": 0,
      "duration_ms": 12100,
      "fade_in_ms": 100,
      "fade_out_ms": 320,
      "gain": 0.8
    }
  ]
}
```

Это пример возможностей схемы, **не** буквальный текущий набор
звуковых событий. В штатной конфигурации NorthStar звучит только
предоставленный `logo.mp3` через `boot/logo.nac`, повторных
программных сигналов нет.

При `transition: "crossfade"` параметр `transition_ms` указывает
длительность пересечения с предыдущим клипом. Если `start_ms`
отсутствует, Sequencer вычисляет его автоматически.
`cut` без перехода начинает клип после предыдущего (или в явно
указанный `start_ms`). Запрещены тройные перекрытия и
отрицательные/неупорядоченные ключевые кадры.

Ключевые кадры:
- `time_ms`: локальная позиция 0..duration_ms;
- `opacity`: 0..1;
- `scale`: 0.5..2, масштаб изображения относительно центра;
- `offset_x`, `offset_y`: смещение относительно центра, пиксели;
- `easing`: тип интерполяции в следующий ключевой кадр.

Временной лимит последовательности — 180 с; лимит клипов — 64;
лимит keyframes/clip — 32; NAC cue event count — 32. Входные
данные валидируются до запуска рендера, чтобы некорректная сцена
не могла приводить к неопределённому UI состоянию.

## Фактическая конфигурация и приёмка

`sharedAssets/ui/startup/logos.json` содержит 3 клипа:

| Клип | Время | Функция |
| --- | --- | --- |
| NorthStar | 0–4.3 с | логотип PNG/YTD, три audio_ripple, original logo.mp3 |
| Rendering Technologies | 4.3–8.3 с | текст/атрибуция, keyframe translation/opacity |
| Jolt/FLECS/V8 | 7.65–12.3 с | 650-мс crossfade с предыдущим, keyframes |

Доказательства:
- `northstarcpp_player.exe` собран и залинкован.
- 4/4 startup CTest PASS: manifest, D3D12 GPU, Vulkan GPU, audio.
- GPU тест снимает 4 кадра фирменного проявления и 4 кадра
  перекрывающегося crossfade **на каждом** рендерере.
- Реальный Vulkan Player открыл `WindFoliageLab/main.nscn`.
  Отчёт: startup.logos enabled=true +693.530 мс,
  startup.logos finished +13091.884 мс,
  первый игровой кадр начат +13092.079 мс, READY,
  0 warnings, 0 failures.
- QA экземпляр Player закрыт штатно; другие процессы не затрагивались.

## Дополнительная приёмка аудио и трассировка переходов

Отдельный smoke проверяет два перекрывающихся клипа, у которых есть
**только локальные** NAC-события. Их абсолютные отметки 700 и 900 мс
обрабатываются в правильном порядке, даже если более ранний клип
содержит более позднее аудиособытие и массив корневых `audio_cues`
отсутствует.

В Player добавлены событийные отчёты `startup.timeline.clip` —
без спама на каждом кадре. Они содержат timestamp, число одновременно
активных логотипов, индексы и имена. Реальная Vulkan-проверка:

- +683 мс: `active_count=1 [0]NORTHSTAR`;
- +4998 мс: `active_count=1 [1]VULKAN / DIRECT3D 12`;
- +8344 мс: `active_count=2 [1]...[2]...`, действительный GPU crossfade;
- +9000 мс: `active_count=1 [2]JOLT PHYSICS / FLECS / V8`;
- +13010 мс: завершение intro;
- +13010 мс: запуск `frame.first`, затем READY, 0 warnings/failures.

## Ограничения / следующий этап

- Всё ещё нет **графического многодорожечного редактора таймлайна**
  внутри Qt Editor; сейчас authoring производится через JSON.
- Crossfade сохраняет единый фон `background_image`; независимые
  анимируемые фоны на каждый клип пока не разработаны.
- `audio_ripple` использует RMS envelope оригинального `logo.mp3`,
  а не аппаратный sample clock аудиоустройства: возможна малая
  ошибка синхронизации на системах с большой output latency.
- Нельзя включать чужие фирменные логотипы без разрешения на их использование.
- Все изменения остаются в локальной рабочей копии без commit/push.
