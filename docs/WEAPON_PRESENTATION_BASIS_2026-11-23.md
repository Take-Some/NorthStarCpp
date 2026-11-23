# Проверка ориентации оружия, muzzle и ADS (23.11.2026)

Репозиторий: NorthStarCpp. Игровая сцена: Projects/AbbyPistolDemo.

## Причина

Original woman_base.rig (71 костей): исходная анимация pistol_aim.ycd
ориентирует WeaponRight вдоль +Z скелета, после presentation RY180
эта ось оказывается направленной назад (-Z).
Пистолет YDD имеет локальный ствол +Z и верх +Y.

## Реализация

- Обычный FPS хват, FPS reload и TPS: к WeaponRight применяется RY180 ровно один раз.
- FPS ADS: камера создает независимый базис +Z; дополнительная коррекция yaw = 0.
- Метаданные presentation, attachment, sockets.muzzle, rearSight и frontSight
  хранятся в Projects/AbbyPistolDemo/assets/scripts/playerConfig.js.
- API weapon/weapon.js и встроенный northstar/bootstrap.js используют одинаковый
  алгоритм выбора attach, а hitscan и projectile используют единый muzzle.
- Отладка NORTHSTARCPP_DEBUG_WEAPON_AXES=1: тусклый RGB = исходный сокет,
  яркий RGB = оружие, белый = muzzle, голубой = barrel, желтый = ray камеры,
  розовый = последняя фактическая трасса от muzzle к точке результата.
- Никаких ECS-объектов, физики или новых зависимостей в диагностике нет.

## Измеренные исходные точки YDD (метры)

rearSight: (0, 0.09189, -0.020); frontSight: (0, 0.09238, 0.178);
muzzle: (0, 0.0738, 0.238).

## Проверки

- Python weapon_pistol_pose_basis_smoke.py: PASS на исходном YMT и YCD.
- JS weapon_ads_visual_controller_smoke.js: PASS (FPS/ADS/TPS, 180/0).
- JS weapon_ballistics_shared_smoke.cjs: PASS (origin, ray, sight, obstruction).
- JS engine_weapon_api_smoke.cjs: PASS.
- C++ northstarcpp_fps_weapon_effects_smoke: PASS.
- Player и Qt Editor: успешная сборка.

Полная визуальная приемка на GPU пока НЕ завершена: QA live ADS (D3D12 WARP)
истек по timeout до записи проверочного маркера. Сцена требует сначала
подобрать пистолет с помощью E; тест не гарантировал получение оружия.
Выполнить игровую проверку обычного хвата, ADS, TPS и перезарядки.

## Включение диагностики

В PowerShell установить переменную окружения
NORTHSTARCPP_DEBUG_WEAPON_AXES=1, затем запустить
C:\Users\Kayla\Documents\NorthStar\Projects\AbbyPistolDemo\Run-LatestPlayer.ps1.
По окончании удалить переменную окружения.

Изменения локальные без commit/push. Коммерческие исходные ассеты
не предназначены для распространения.
