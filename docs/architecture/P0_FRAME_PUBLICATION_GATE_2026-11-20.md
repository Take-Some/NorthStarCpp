# NorthStarCpp: P0 runtime World Origin × Streaming/Physics × Frame Task Graph
Дата: 20 ноября 2026 г.
Репозиторий: `C:\Users\Kayla\Documents\NorthStar\NorthStarCpp`

## Цель
Связать *действующий* игровой цикл Player с уже реализованными Core Math/World Origin, NEF8 RuntimeTaskGraph и синхронизацией SceneWorld/Physics. Нельзя объявлять полный транзакционный rebase или полный CPU/GPU/Physics Resource Lifecycle, пока не готовы реальные provider-level адаптеры и GPU fence.

## Реализовано

### 1. Публикация игрового кадра (P0)
Новый `engine/northstarcpp/modules/api/include/northstarcpp/core/frame_publication.hpp`:
- `FramePublicationGate` владеет одним опубликованным `RuntimeFrameEpoch`.
- `publish(before, after, navigation_required, navigation_synchronized, physics_required, physics_synchronized)` проверяет:
  - одинаковые origin revision и double-координаты до/после подготовки сцены;
  - неизменность AssetStore/VFS mount generation;
  - отсутствие отката scene generation и изменения fixed tick внутри публикации;
  - завершение требуемых шагов Navigation/Physics.
- `may_render(current)` разрешает использовать снимок только при полном совпадении origin/scene/asset/fixed-tick эпох; новая публикация получает новый serial.
- `invalidate()` вызывается при rebuild, очистке ассетов и начале нового scene update; устаревший снимок использовать нельзя.
- Никакой собственный worker pool или новый графический/физический провайдер не создаётся.

### 2. Привязка к реальному Player
`engine/northstarcpp/modules/editor/window_scene_streaming.hpp/.cpp`:
- `WindowSceneStreaming::update` снимает исходный epoch перед selection NEF8, после чего уже существующие системы выполняют обновление SceneWorld, NEF8, Navigation, PhysicsScene::sync_scene_residency, asset prefetch.
- После успешной синхронизации публикуется новый epoch. При исключении публикации нет.
- `frame_ready_for_render()` проверяет актуальность опубликованного снимка прямо перед отрисовкой; для сцен без SceneWorld остаётся прежнее fallback-поведение.
- В epoch пока передаётся `fixed_tick=0` как placeholder, поскольку Player ещё не экспортирует глобальный simulation tick. **Не считать это подтверждением глобального fixed-tick согласования**.

`engine/northstarcpp/modules/editor/window_runtime_frame_loop.inc`:
- Все **четыре** ветки `graphics->draw` (Editor/Play, scripted FPS, FPS, обычный gameplay) защищены одинаковой проверкой.
- При несовпадении эпохи конкретный draw пропускается; причина выводится в `[WARN] [engine.frame]` с ограничением частоты.
- Это предотвращает потребление устаревшего снимка сцены; **не замещает** GPU-проверку fence/ресурсов.

### 3. Интегрированный Task Graph (существовавший механизм сохранён)
`modules/host/scene_chunk_streaming.cpp` уже выполняет NEF8 `read packed -> decode` через `RuntimeTaskGraph(asset_tasks())` с VFS-epoch и отменой. Новая frame-publication проверка проходит *после* применения результатов к SceneWorld и синхронизации коллизий. Таким образом, две ранее раздельные фазы согласованы одной координатной/VFS эпохой, без копирования загрузчика.

## Тесты и наблюдаемая проверка
- `tests/runtime_coordination_smoke.cpp`: добавлены проверки `FramePublicationGate` — успешный commit, инкремент serial, отказы при изменении World Origin, asset generation, scene generation, fixed tick, отсутствующей Navigation/Physics готовности, rewind поколения и reset.
- `tests/player_world_origin_runtime_smoke.py`: реальный Player с V8 на временной копии CharacterSwitchLab; дополнительно проверяет отсутствие предупреждений об отклонённой публикации на стабильной сцене.
- CMake `northstarcpp_runtime_coordination_smoke` и `northstarcpp_player`: **BUILD PASS**.
- CMake `northstarcpp_editor_qt`: **BUILD PASS** (после повторной команды; первый вызов был остановлен timeout инструмента, не ошибкой компиляции).
- Targeted CTest: **11/11 PASS**, включая Runtime Coordination, World Foundation, Jolt Physics, Jolt Residency, Scene Runtime Jolt, Scene Sectors, Scene Async VFS, Asset Streaming VFS/CPU, GPU Asset Residency, real Player World Origin Runtime.
- Отдельный повторный real-Player World Origin QA: **1/1 PASS** с новой проверкой отсутствия rejected-frame журнала.
- Не проверялись полная 15-минутная игровая сцена, аппаратные GPU timestamps, обе графические платформы D3D12/Vulkan на идентичном кадре и GUI-визуализация полного Editor.

## Невыполненное, блокирующее production
1. **World Rebase:** нет всех настоящих `prepare/apply/rollback` адаптеров Jolt/Bullet, Flecs, Camera, Animation, Navigation, World Partition, Render. Публикация origin по-прежнему fail-closed; rebase автоматически не включён.
2. **Полный Fixed Tick:** `RuntimeFrameEpoch.fixed_tick` нужно получать от единого `Player SimulationClock`. Текущий gate защищает границу update→render и не заменяет единый физический барьер.
3. **Resource Lifecycle:** NEF8 CPU-decoded и Physics residency участвуют в подготовке сцены. GPU Asset Residency пока не прикреплён к per-cell/Entity readiness; нет одного `ResourceHandle{type,id,generation}`, общей CPU/GPU/Physics policy и GPU-fence retirement для объектов.
4. **Task Graph:** данные NEF8 уже идут через DAG, но порядок всей симуляции, скриптов, анимации и GPU-проходов пока не выведен на один DAG. Запускать Jolt/Render из фоновых задач запрещено.
5. **Стресс и приёмка:** нет количественного доказательства отсутствия дрожания пассажиров в движущемся городе на больших координатах, резких остановок или загрузки коллизий после stream-out/stream-in.

## Следующий практический цикл
A. Ввести единый `SimulationClock` / fixed tick с публикацией immutable frame receipts; тесты Pause/Resume/Eject и rebase cancellation.
B. Реализовать *отдельно и через провайдер* rebase-адаптеры ECS и Jolt, затем Camera/Animation/Navigation/Partition/Render с откатом на отказе.
C. Ввести `ResourceHandle` с поколением, readiness-битами CPU/Physics/GPU и ref/fence retirement, используя нынешние AssetStore, SceneWorld и GpuAssetResidencyManager вместо второго менеджера.
D. Перевести подготовку Nav, VFS, CPU material/mesh и render-preparation на один DAG с безопасными владеющими потоками; запретить публикацию устаревшего результата.
E. На одной большой сцене измерить p50/p95/p99 CPU/GPU, chunk latency, VRAM, длительные поездки и неподвижность пассажира относительно транспорта.

Не выполнялись commit, push, очистка чужих uncommitted изменений, импорт GTA V/RAGE source или замена production dist.
