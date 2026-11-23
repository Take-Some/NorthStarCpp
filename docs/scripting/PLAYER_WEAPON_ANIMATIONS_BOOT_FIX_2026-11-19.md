# Исправление запуска Player: Assets.weaponAnimations

Дата: 2026-11-19

## Симптом

Запуск из out/build/northstarcpp_player.exe прерывался при загрузке
scripts/playerConfig.js: TypeError: Assets.weaponAnimations is not a function.
Провайдер Jolt и другие фазы до scripts.initialize проходили успешно.

## Причина

Компилируемый engine bootstrap защищён и загружается через
embedded_script_api (scripts/northstar/bootstrap.js) непосредственно из
исполняемого файла. Это не JS-модуль, который можно обновить заменой NSP.

В исходном API assets/assets.js и текущем shared NSP метод
Assets.weaponAnimations(kind) уже существует. Однако исполняемый файл
out/build/northstarcpp_player.exe был старше сгенерированного
out/build/generated/northstar_embedded_api_scripts.cpp и libruntime.a.
Смешанная версия проекта и встроенного SDK вызвала исключение.

Дополнительно тест композиции SDK обнаружил, что объединённый
sharedAssets/api/northstar/bootstrap.js не соответствовал модульным
источникам. Перегенерирован tools/dev/compose_northstar_bootstrap.py.

## Исправление

1. Перегенерировать SDK из исходных модулей, без ручной правки
   скриптов конкретных проектов.
2. Пересобрать out/build/northstarcpp_player.exe и зависимые модули,
   включая встроенный NorthStar API.
3. Добавить tests/player_sdk_boot_compat_smoke.py и CTest
   northstarcpp_player_sdk_boot_compatibility, проверяющий реальный
   no-window Player runtime bootstrap на четырёх проектах.

## Проверка

Из корня репозитория:

    python tools/dev/compose_northstar_bootstrap.py --root engine/northstarcpp/resources/sharedAssets/api --verify
    cmake --build out/build --target northstarcpp_player --parallel 4
    ctest --test-dir out/build -R "^northstarcpp_(sdk_bootstrap_composition|player_sdk_boot_compatibility)$" --output-on-failure

После финальной сборки: 2/2 CTest PASS.

Прямой запуск --runtime-init-smoke --fps --scene:
- Projects/NorthStarFirstPersonPlatform/main.nscn — exit 0, READY, 0 warnings/failures
- Projects/AbbyPistolDemo/main.nscn — exit 0, READY, 0 warnings/failures
- Projects/NorthStarWeaponRange/main.nscn — exit 0, READY, 0 warnings/failures
- Projects/KaylaNightCity/main.nscn — exit 0, READY, 0 warnings/failures

Более узкий тест первого лица дополнительно зафиксировал запись
[engine.weapon] Equipped Pistol, то есть загрузку конфигурации оружия.

## Ограничения

Тест подтверждает подлинный pipeline инициализации ECS/Physics/V8 без окна.
Графическое отображение кадра, интерактивный ввод и производительность
Night City в этом тесте не проверялись. Изменения исходных конфигураций
персонажа не потребовались. Никакого commit, push или dist deployment нет.
