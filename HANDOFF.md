# RoR-Android — HANDOFF (состояние на 15 декабря 2026, после доводки физики)

Цель: Android-приложение, которое запускает моды Rigs of Rods (`.zip` / `.truck`) из выделенной папки
и даёт ездить на них. Владелец репозитория: egorcookie/RoR-Android (приватный).
Токен GitHub НЕ хранится в этом файле: нужен новый fine-grained токен (только RoR-Android, права
Contents, Actions, Workflows = Read and write). Пользователь пишет по-русски, отвечать по-русски. Он просил экономить токены.

## Ветки
- `wip-driving` — рабочая ветка приложения. Пуш в неё запускает сборку APK (workflow `build-ror-apk.yml`).
- `wip-drivetrain` — зеркало `wip-driving` (влита, можно удалить). Ветка по умолчанию в репозитории — `main` (старая, отстаёт): работать в `wip-driving`.
- Пуш только в `HANDOFF.md` сборку не запускает (фильтр путей), пуш в ror-app/** или ror-parser/** запускает.
- `ci-logs` — служебная: workflow кладёт сюда хвост лога сборки (`build-ror-apk.log`).
- Опубликованный APK: релиз `latest` (https://github.com/egorcookie/RoR-Android/releases/tag/latest). Там актуальная сборка (коммит 3d9a13a: двигатель, препятствия, повреждения), на телефоне НЕ проверена.

## Устройство проекта
- `ror-parser/` — физика и парсер (C++17, без OGRE):
  - `mini_rig.h` — симулятор (узлы, балки, колёса, земля, рулевая гидравлика, трансмиссия). Шаг 0.0005 с.
  - `mini_drive.h` — порт двигателя RoR (кривая момента, сцепление, автомат) и дифференциалов.
  - `mini_spawner.cpp` — `RigDef::Document` -> `mini::RigModel` (узлы, балки, meshwheels2, engine/engoption/torquecurve/axles/brakes/TC/ABS).
  - `rig_loader.{h,cpp}` — файл в памяти -> модель. `ogre_min.{h,cpp}` — минимальная замена libOgreMain (MemStream, StringUtil, Exception, Vector3::ZERO).
  - `stubs.cpp` — заглушки RoR (Console, Application). `shim/` — мелкие подмены заголовков RoR.
  - Тесты: `build_parser_test.sh` (собирает truckdump, rigsim_test, drive_test в `build/`).
    `./build/drive_test <truck>` — сценарий (разгон/руль/тормоз/назад), `./build/drive_test <truck> accel` — 0–100 км/ч и максимум.
  - `trucks/demo_car.truck` — моя оригинальная простая машина (без секции engine, идёт по запасной упрощённой ветке).
  - `rigs-of-rods/` — клон исходников RoR (в git не входит; `build_parser_test.sh` и `build_apk.sh` клонируют сами).
- `ror-app/` — Android-приложение: `game.{h,cpp}` (интерфейс, камера, GLES2-рендер каркаса, шаг физики),
  `mods.{h,cpp}` (поиск модов, чтение zip через miniz), `android_main.cpp` (NativeActivity, EGL, касания, JNI-запрос доступа к памяти),
  `CMakeLists.txt`, `build_apk.sh` (NDK + aapt2, без Gradle), `host_test.cpp` (прогон на ПК через Mesa EGL, сохраняет кадры в PPM).
  Шрифт — stb_easy_font (только ASCII), поэтому интерфейс на английском.
- Папки модов на телефоне: `/sdcard/RoR-Android/mods` и `Android/data/org.rorandroid.drive/files/mods`. Пакет `org.rorandroid.drive`, minSdk 26, targetSdk 33, только arm64-v8a.

## CI и как читать результат
- Пуш в `wip-driving` (пути ror-app/**, ror-parser/**, workflow) запускает сборку (~3 мин): ставит ninja, zip, libogre-1.12-dev, libfmt-dev, libois-dev, angelscript-dev
  (нужны ТОЛЬКО заголовки), собирает NDK (clang, на раннере NDK 30), кладёт APK в релиз `latest`, пишет лог в `ci-logs`.
- Репозиторий приватный: `raw.githubusercontent.com` отдаёт 404. Лог читать через API с токеном:
  `GET /repos/egorcookie/RoR-Android/contents/build-ror-apk.log?ref=ci-logs` с заголовком `Accept: application/vnd.github.raw`.
  Статус: `GET /repos/.../actions/runs?branch=wip-driving&per_page=1`.
- Грабли, на которые уже наступали: в NDK 30 нет `ALooper_pollAll` (используем `ALooper_pollOnce`, minSdk 26); `cp -rL` при копировании
  заголовков; определение `const Vector3 VectorBase<3,float>::ZERO(0,0,0);` (без `template<>`) нужно и GCC, и Clang; libc++ статически.

## Что выяснено про физику (важно, не терять)
1. Тяга: RoR упорядочивает осевые узлы колеса так, чтобы у второго z больше (`ActorSpawner`, ~стр. 4630). Без этого момент левого и правого колёс шёл в противоположные стороны. Исправлено в `mini_spawner.cpp`. Вперёд в RoR = −x.
2. Земля: жёсткая «привязка» узла (`pos.y=0, vel.y=0`) заставляла узлы шин подпрыгивать и терять тягу. Заменено портом `primitiveCollision` (нормальная реакция плюс трение Стрибека, модель `concrete`: va=3, ms=1.2, mc=0.75, t2=0.01, vs=6, alpha=2).
3. Двигатель: `Engine.cpp` портирован (авто режим, `doUpdate` раз за кадр = каждые 33 шага). Особенность RoR, воспроизведена: `ProcessEngoption` передаёт shift_time и clutch_time в SetEngineOptions в перепутанном порядке.
4. Дифференциалы: если есть секция `axles`, момент ×2 «для совместимости» (как в RoR). Без неё межколёсные дифференциалы вязкие, межосевые тоже.
5. Контроль тяги и ABS (в Accord включены): без TC ведущие колёса уходят в раскрутку (38 м/с при 4 м/с). Порог проскальзывания 0.25 как в RoR.
6. Результат без воздушного сопротивления: Accord 0–100 км/ч за 9.4 с, 5 передач, >175 км/ч.

## Рабочее окружение ассистента (что реально понадобилось)
- Клон: `git clone https://x-access-token:<TOKEN>@github.com/egorcookie/RoR-Android.git`. Сетевые домены песочницы ограничены: github.com, api.github.com, raw/codeload, pypi, npm, archive.ubuntu.com.
- Перед `apt-get install` нужен `apt-get update`. Пакеты: `g++ libogre-1.12-dev libfmt-dev libois-dev angelscript-dev` (имя `angelscript-dev`, не `libangelscript-dev`);
  для host_test ещё `libegl-dev libgles2-mesa-dev libgl1-mesa-dri`. Для PPM -> PNG: `pip install pillow --break-system-packages`.
- `build_parser_test.sh` первый раз собирается ~100 с (клонирует RoR, `rigs-of-rods/` в .gitignore). Исходники RoR читать в `ror-parser/rigs-of-rods/source/main/`.
- host_test: `bash ror-app/build_host_test.sh`, запуск `EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 ror-parser/build/host_test <папка с zip>`; без этих переменных `egl init failed`.
  miniz.c надо собирать gcc отдельно (g++ ругается). Сценарий: меню -> тап по первой записи -> газ 10 с -> кадры /tmp/shot_*.ppm.
- Мод: `accord23.zip` (Gabester, Honda Accord Hatchback; внутри accord.truck, accordb/c/d.truck). Распаковать и гонять `drive_test` напрямую по .truck.
  Парсер выдаёт безобидные warn по секции flares.

## Факты об исходниках RoR (сверено с клоном от 14.12.2026, не терять)
- Сопротивление воздуха: `ActorForcesEuler.cpp` CalcNodes ~стр. 1665: на КАЖДЫЙ узел `F = -DEFAULT_DRAG*|v|*v` (+ малая турбулентность), `DEFAULT_DRAG=0.05`.
  `surface_coef` узла к этому НЕ относится (только жидкость в Collisions.cpp). `ar_disable_aerodyn_turbulent_drag` нигде не выставляется. `fusedrag` делит на число узлов, но это для самолётов.
- Трение: `primitiveCollision` (collision/Collisions.cpp ~1257): `G = Freaction * gm.strength * node.friction_coef`. Для meshwheels2 узлы шины создаёт `BuildWheelObjectAndNodes`
  (ОДНО кольцо, `friction_coef` из `node_defaults`), поэтому мой спавнер с одним кольцом верен; а `wheels2` (ProcessWheel2) имеет кольца обода и шины и `friction = wh_width*WHEEL_FRICTION_COEF(2.0)` — не портировано.
- Балки: `ProcessBeam`: k, d, strength = `GetScaledBreakingThreshold()`; порог деформации = `max(deform, creak) * scale.deformation_threshold_constant`
  (BEAM_DEFORM=400000, BEAM_CREAK_DEFAULT=100000, plastic по умолчанию 0). Дальше `CalcBeams` (ActorForcesEuler.cpp 1211+), портировано в `RigSim::step`.
  Поломка балки у RoR не происходит, если узел входит в кабину (`nd_cab_node`) и у него <3 живых балок: у меня этой проверки нет.
- Ручной тормоз: `hbrake = m_handbrake_force` (по умолчанию 2*brake_force, секция brakes может задать parking_brake_force), на колёсах с braking != FOOT_ONLY, добавляется к `adbrake` после ABS.
- Константы: SimConstants.h (DEFAULT_MINIMASS=50, MIN_BEAM_LENGTH=0.1, SUPPORT_BEAM_LIMIT_DEFAULT=4, DEFAULT_SPRING 9e6, DEFAULT_DAMP 12000).
- Нумерация передач: -1 задний, 0 нейтраль, 1.. вперёд; `gear_ratios_[gear+1]`.

## Факты о моде Accord (для проверок)
- 393 узла, 2231 балка, 4 колеса (meshwheels2), масса в модели 1119 кг (`globals 50, 1000`: сухая 50, груз 1000 по загруженным узлам; minimass 2).
- Двигатель: 1900–5500 об/мин, 170 Н·м, дифференциал 4.066, 5 передач (3.181/1.842/1.250/0.937/0.711), `engoption` тип c; включены TC и ABS.
  Первая передача упирается в ~48 км/ч при 5500 об/мин (это норма).
- `set_beam_defaults_scale 0.80, 0.13, 0.56, 0.61`; `set_node_defaults` трения 0.65 (кузов) / 0.89 (колёса).
- Эталон моих тестов после правок: Accord 0–100 за 11.2 с (150 км/ч и растёт при 40 с), accordc (4WD) 5.5 с, demo_car 13.4 с.
  Обычная езда: 0 сломанных балок. Лобовой удар 62 км/ч: ~40 сломанных, устойчиво. Скорость расчёта ~30x реального времени на ПК, на телефоне неизвестна.

## Сделано в этой итерации
- Сопротивление воздуха: режим `DRAG_ROR` (формула RoR как есть, 0.05 на узел) оставлен для сравнения, по умолчанию `DRAG_AREA`:
  полное сопротивление = 0.5*1.2*Cd(0.4)*S, S = 0.8*ширина*высота, делится на число узлов. Причина: по формуле RoR у Accord (393 узла)
  потолок ~45 км/ч при реалистичном двигателе (170 Н·м, ~100 кВт), что явно не задумка мода. Код RoR сверен (ActorForcesEuler.cpp, флагов отключения нет),
  так что расхождение с настоящим RoR не объяснено. Результат Accord: 0–100 за 11.2 с, ~150 км/ч и растёт (accordc, полный привод: 0–100 за 5.5 с).
  Проверить: пользователь измеряет Accord в RoR; `drive_test <truck> accel drag=ror` даёт старое поведение.
- Трение узлов (`friction_coef`) теперь в `SimNode/N` и в `contact()`: тело 0.65, колёса 0.89 (из set_node_defaults).
- Единая контактная функция `contact()` (порт `primitiveCollision`) для земли и препятствий.
- Препятствия (`mini::Obstacle`, коробки и цилиндры, статичные): `buildCourse()` в `mini_rig.h` расставляет их при `init()` относительно машины
  (3 ящика, столб, бетонный отбойник на 55 м, стена на 80 м). Отключить: `sim.course = false`, или задать свой список в `sim.obstacles`.
- Деформация и поломка балок (порт `CalcBeams`): только обычные балки секции beams (пороги из set_beam_defaults + scale); шины, амортизаторы,
  гидравлика не ломаются. Нет проверки `nd_cab_node` (кабин нет). Сломанные балки не рисуются, на HUD счётчик.
- Ручной тормоз (кнопка HAND): сила 2*brake_force или parking_brake_force, только на колёсах не «только ножных».
- HUD: обороты, передача, повреждения. Убраны `NOREACT`, `NODRAG`, `dbg`.
- Тесты: `drive_test <truck> [accel|crash] [nocourse] [drag=ror]`; `ror-app/build_host_test.sh` собирает прогон приложения на ПК
  (запуск с `EGL_PLATFORM=surfaceless`, кадры в /tmp/*.ppm).

## Открытые вопросы / что осталось
- Сглаживание педалей (4/с вверх, 8/с вниз; тормоз 6/10) — мои оценки, не из RoR.
- Лёгкий увод Accord вбок при полном газе без руля (~6% пути) — не разбирался.
- Деформация: остановка с 62 км/ч об отбойник за ~0.5 с (≈3.5 g), 40 сломанных балок; реальные значения RoR не сверялись.
- Препятствия статичные (нельзя сдвинуть ящик).
- Не портировано: турбина (`engturbo`), transfercase, ручное переключение передач, наддув/звук, статистика g-сил, замена БД материалов.
- Рендер — только каркас; меши, текстуры и карты не загружаются. Земля плоская.

## Как продолжить в новом чате
1. Пользователь создаёт новый токен (старый засветился в чате, его надо отозвать) и присылает вместе с `accord23.zip` и этим файлом.
2. Клонировать, `git checkout wip-driving`.
3. `cd ror-parser && bash build_parser_test.sh`, затем `./build/drive_test <truck> accel nocourse` и `crash` — сверить с эталоном выше.
4. Предложения по порядку: (а) спросить, как поехал APK на телефоне (FPS, `slow motion` в HUD, управление), (б) если есть замеры Accord из настоящего RoR (0–100 и максимум) —
   подогнать `Cd` в `computeDrag()`; (в) подвижные препятствия / разбиваемые ящики; (г) ручное переключение передач и кнопка N; (д) расследовать увод вбок;
   (е) wheels2 (кольцо обода) и остальные типы колёс — многие моды их используют; (ж) по возможности загрузка .mesh для визуала.
5. После правок физики: пересобрать, прогнать `drive_test` на accord/accordc/demo_car, пушить в `wip-driving`, проверить CI (см. выше), обновить этот файл.
6. Токен в файл и в коммиты не писать.
