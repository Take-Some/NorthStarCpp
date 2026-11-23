# NorthStarCpp — sharedAssets / GTA Traffic Signal Prefabs

Дата: 2026-11-19. Подсистемы: Vehicle Traffic, JunctionController, Scene V3, NEF8, VFS.

## Готовые шаблоны

| Путь в Engine Shared Assets | Подлинный GTA V источник | Состав |
| --- | --- | --- |
| `prefabs/traffic/traffic_light_01a.nprefab` | `prop_traffic_01a.yft` | root + 4 YDR original + 3 emissive lenses |
| `prefabs/traffic/traffic_light_02a.nprefab` | `prop_traffic_02a.yft` | root + 1 YDR original + 3 emissive lenses |

Префабы представлены штатными Scene V3 `.nprefab`. Размещайте из **Content Browser → Engine Shared Assets → prefabs → traffic**. Инстанцирование сохраняет иерархию, перемещает её целиком и переназначает стабильные ID.

Оригинальные GTA-меши не пересозданы: для обеих моделей сохранены 4876 базовых треугольников, 13 текстур. Из оригинальных 24-треугольных поверхностей линз выделены ещё 6 управляемых emissive-объектов.

## Автоматическое управление

Компонент корня префаба:

```text
northstar.vehicle.signal_controller (schema v1): "auto 12 3 15 0"
```

Формат: `signal_id green_seconds yellow_seconds red_seconds phase_offset_seconds`.

`auto` означает **уникальный ID по стабильному идентификатору корня каждого экземпляра**. Все три дочерние линзы используют компонент `northstar.vehicle.signal_lens` со значением `red`, `yellow` или `green`. Их ID разрешается по родительской иерархии. При дублировании они остаются независимыми.

В runtime светофор автоматически регистрируется в `JunctionController`, даже когда нет автомобиля. Фаза контроллера используется для AI и видимости только одной линзы, без второго таймера. Рендер не изменяет авторскую сцену.

### Использование V8/TypeScript

```javascript
import { Vehicle } from "@northstar/engine";

// trafficLightEntity — корневой или дочерний SceneEntity префаба.
const id = Vehicle.signalIdForEntity(trafficLightEntity.index);
Vehicle.setSignal(id, "red");
Vehicle.setSignal(id, "yellow");
Vehicle.setSignal(id, "green");
Vehicle.setSignal(id, "auto"); // вернуть автоматический цикл
```

Для совпадения с графом дорог `.nroads` установите в корневом компоненте конкретный ID, например `"17 12 3 15 0"`, а в линии графа `<Link ... signal="17"/>`. Если оставлено `auto`, значение можно узнать из `Vehicle.signalIdForEntity` и прописать его в дорожном графе. Сигналы графа имеют приоритет по длительностям.

## Локальное размещение оригинальных ресурсов

Исходные модели и текстуры Rockstar находятся в лицензированной установке пользователя:

```text
C:\Games\Grand Theft Auto V\x64h.rpf
  levels/gta5/props/roadside/v_traffic_lights.rpf
    prop_traffic_01a.yft
    prop_traffic_02a.yft
    prop_trafficlight.ytd
```

Повторный импорт при наличии оригинальных OBJ/PNG, извлечённых RPFView/rage CLI:

```powershell
python tools/dev/import_traffic_signals.py
python tools/dev/install_traffic_prefabs.py
```

Геометрия устанавливается в `sharedAssets/models/vehicle_lab/`, материалы — `sharedAssets/materials/original_traffic.ymat`, текстуры — `sharedAssets/textures/vehicle_lab/original_traffic.ytd`. Файлы в Git **не добавляются**; Asset Pipeline и NSP packer намеренно исключают именно эти приватные бинарные ресурсы. В опубликованном движке остаются только определения префабов: для полноценного отображения пользователю потребуется собственный законный импорт оригинальных игровых ресурсов.

## Проверки

- `northstarcpp_traffic_signal_import` — original geometry, materials, textures, UV.
- `northstarcpp_traffic_prefab` — оба префаба, два экземпляра каждого, отдельные ID, phase switching, VFS между тремя проектами, Scene V3 roundtrip.
- `northstarcpp_vehicle_runtime_domains` — связь сигнала с `JunctionController`, auto/manual и сохранность авторского Scene.
- `tools/pack_nsp.py` и `tools/asset_pipeline.py` — одинаковое исключение локальных лицензируемых игровых ассетов.
- Визуальный GPU-QA для D3D12 и Vulkan, включая яркость, HDR/Bloom и точное размещение у стоп-линии — отдельная задача, не подтверждена этими unit-тестами.

```powershell
ctest --test-dir out/build -R "^northstarcpp_(gta_traffic_prefab|gta_traffic_signal_import|vehicle_runtime_domains)$" --output-on-failure
```

Все изменения локальные; `commit`, `push` и замена production `dist` не выполнялись.
