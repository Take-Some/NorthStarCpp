# TLOU2 Remastered — оригинальные анимации перезарядки Эбби

**Дата:** 19 ноября 2026.
**Исходная установка:** C:\Games\The Last of Us Part II Remastered
**Область:** только локальное исследование; оригинальные бинарные ресурсы не подлежат включению в публичную поставку движка.

## Подтверждённые источники

Индекс remap.txt содержит actor97/anim-player-gun-abby.pak, actor97/anim-abby-player-hands.pak, actor97/anim-player-gun-shared.pak и dc1/part-module/part-actor-anim-player-gun-abby.bin. Все три PAK адресно извлечены из build/pc/main/sp-common.psarc. Архив — DSAR 3.1 (LZ4) поверх PSAR 1.4; исходный PSARC не менялся.

Локальная директория, исключённая из Git:

    out/build/private_tlou2/
      animation/
        anim-player-gun-abby.pak       (10 709 744 байт)
        anim-abby-player-hands.pak       (106 592 байта)
        anim-player-gun-shared.pak     (13 608 336 байт)
      abby_pistol_reload_ice/
        manifest.json
        abby-pistol-reload-stand-tac-{part,add,gun}.iceanim
        abby-pistol-reload-no-pack-stand-tac-{part,add,gun}.iceanim
        abby-pistol-reload-no-pack-crouch-tac-{part,add,gun}.iceanim
        ref-anim-abby-pistol-reload-stand.iceanim
        ref-anim-abby-pistol-reload-crouch.iceanim

Экстрактор NaughtyDogPak распознал 1326 ANIM в anim-player-gun-abby.pak, из них 203 содержат «reload» в названии. Выделено **11 подтверждённых ICE-буферов, 54 240 байт**: три тройки по суффиксам part/add/gun и два ref-anim. У всех 11 файлов заголовок ICE 02 01 43 41; контрольные SHA-256, исходные смещения и размеры записаны в manifest.json.

Адресное извлечение воспроизводится инструментом tools/dev/tlou2_psarc_local.py, а общий пакетный конвейер уже реализован в tools/dev/tlou2_dsar_selective_extract.py и tools/dev/tlou2_extract_ice_animation_buffers.py.

## Проверка ICE-исходников (дополнение 19 ноября)

Добавлен fail-closed аудит `tools/dev/audit_abby_reload_ice.py`: контроль исходного манифеста, SHA-256, сигнатуры, внутреннего размера ICE и комплектности трех групп `part/add/gun`. Подтверждено **11/11 оригинальных источников** и 3 тройки; два модульных теста проходят (подмена байта и неполный комплект отвергаются).

В заголовке по смещению 14 найден кандидат поля количества отсчётов (55 у 9 клипов, 1 у 2 ref-анимаций), по смещению 44 — кандидат временного шага 0.033333335 c. **Это предварительные интерпретации, а не спецификация ICE**; извлечение скелетных каналов, TRS, YCD и совместное воспроизведение всё ещё не реализованы.

Команды QA из корня репозитория:

```powershell
python tools/dev/audit_abby_reload_ice.py
python -m unittest discover -s tests -p test_abby_reload_ice_audit.py -v
```

Аудит не экспортирует исходные байты, не устанавливает ассеты в публичные проекты и не меняет прежнюю анимацию перезарядки.

## PAK-channel links и YMT binding audit (дополнение)

`audit_abby_reload_ice.py` теперь поддерживает `--pak` и `--ymt`, с отчётом в приватном `out/`. Проверено **11/11** исходных связей ANIM → ICE → ANIM_RAWCHANNELS, байтовое совпадение каждого ICE с PAK, границы указателей и наличие адреса блока каналов. Первые `uint32` в ANIM_RAWCHANNELS имеют значения 3 для `part`, 1 для `add`, 2 для `gun`, 5 для `ref-anim`. Это **предварительно исследованные поля**; семантика и mapping к joint IDs не установлены.

Проверен импортированный `engine/northstarcpp/resources/sharedAssets/characters/abby/models/abby.ymt`: **1033 сустава**, непрерывная индексация, допустимая иерархия (включая отдельный `root_helper`), конечные и нормализованные bind-кватернионы, положительные масштабы, наличие `l_wrist`, `r_wrist` и обоих `*_hand_prop_attachment`. Это структурный аудит скелета, **не** ретаргетинг исходных каналов.

```powershell
python tools/dev/audit_abby_reload_ice.py --pak out/build/private_tlou2/animation/anim-player-gun-abby.pak --ymt engine/northstarcpp/resources/sharedAssets/characters/abby/models/abby.ymt --report out/build/private_tlou2/abby_pistol_reload_ice/audit.json
python -m unittest discover -s tests -p test_abby_reload_ice_audit.py -v
```

Новые тесты **3/3 PASS** на локальных источниках, включая ссылочную проверку настоящего PAK и настоящего YMT. Никаких декодированных оригинальных TRS или игровых YCD не получено. Синхронный playback, notify, визуальная проверка D3D12/Vulkan остаются заблокированными декодером.

## Граница готовности

Реальные исходные анимационные данные найдены и сохранены в виде ICE, но **ключевые кадры ICE не декодированы**. Названия part/add/gun сами по себе не доказывают структуру блендинга или семантику каждого канала. Новые ICE ещё не являются игровыми NEF8/YCD и не загружены в Player.

Следующий этап: валидировать декодирование ICE -> joint-local TRS, реконструировать временные шкалы и соответствие костей скелету Abby, согласовать тело/additive/gun, скомпилировать NorthStar YCD и проверить в D3D12/Vulkan. Не применять поддельные ключи, нулевые клипы или только визуальную имитацию.

Ранее подготовленный NorthStar-клип animations/weapon/pistol/military-pistol.ycd@p-reload (1,8 секунды) — отдельная уже декодированная анимация; новый извлечённый источник не подменяет его до завершения декодирования и проверки.

## Права и распространение

Оригинальные PAK/ICE расположены только в игнорируемой Git директории out/. Не коммитить игровые материалы, не включать в engine/northstarcpp/resources/sharedAssets, общий NSP, dist или распространяемый проект без разрешения правообладателей. Извлечение не меняло файлы игры и не использовало обход защиты.
