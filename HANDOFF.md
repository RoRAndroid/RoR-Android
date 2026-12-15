# RoR-Android — HANDOFF (состояние на 15 декабря 2026)

Цель: Android-приложение, которое запускает моды Rigs of Rods (`.zip` / `.truck`) из выделенной папки
и даёт ездить на них. Владелец репозитория: egorcookie/RoR-Android (приватный).
Токен GitHub НЕ хранится в этом файле: нужен новый fine-grained токен (только RoR-Android, права
Contents, Actions, Workflows = Read and write). Пользователь пишет по-русски, отвечать по-русски. Он просил экономить токены.

## Ветки
- `wip-driving` — рабочая ветка приложения. Пуш в неё запускает сборку APK (workflow `build-ror-apk.yml`).
- `wip-drivetrain` — НЕ собирается в CI. Здесь свежие, ещё не выкатанные правки трансмиссии (см. ниже). Влить в `wip-driving` после проверки.
- `ci-logs` — служебная: workflow кладёт сюда хвост лога сборки (`build-ror-apk.log`).
- Опубликованный APK: релиз `latest` (https://github.com/egorcookie/RoR-Android/releases/tag/latest). Там версия со СТАРЫМ упрощённым двигателем.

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

## Открытые вопросы / что осталось
- **Воздушное сопротивление.** В коде RoR: на каждый узел `F = -0.05 * |v| * v` (`DEFAULT_DRAG`, `ActorForcesEuler.cpp` ~1665). У Accord 393 узла, и с этим сопротивлением потолок ~45 км/ч.
  Я воспроизвёл формулу один в один, но результат подозрительно слабый. Возможно, что-то упущено (не нашёл). Нужно сравнить с поведением Accord в самом RoR (пользователь может измерить 0–100 и максимум).
- **Трение шин по узлам.** В RoR `node.friction_coef` берётся из `set_node_defaults` (второе число; у Accord 0.65 для обычных узлов, 0.89 для колёс), у меня везде 1.0 (`groundForce`). Нужно добавить поле friction в `SimNode`, заполнять в спавнере и умножать в `groundForce` (`G = Freaction * strength * friction_coef`).
- Сглаживание педалей (4/с вверх, 8/с вниз; тормоз 6/10) — мои оценки, не из RoR.
- Остатки отладки в `mini_rig.h`, УБРАТЬ перед выкаткой: переменные окружения `NOREACT` (отключение реакции момента) и `NODRAG` (отключение сопротивления); счётчики `dbg`.
- Не портировано: турбина (`engturbo`), transfercase, ручной тормоз, ручное переключение передач, наддув/звук, статистика g-сил, замена БД материалов.
- Интерфейс: добавить на HUD обороты и передачу (в симуляторе есть `engineRpm()`, `gear()`, `hasEngine()`), кнопку N/выбор передачи.
- Рендер — только каркас; меши, текстуры и карты (`.mesh`, `.dds`, `.terrn2`) не загружаются. Земля плоская.
- После правок физики: пересобрать `build_parser_test.sh`, прогнать `drive_test` на Accord (`accord.truck`, `accordc.truck`, полный привод) и на `demo_car.truck`, затем пушить в `wip-driving` и проверить APK на телефоне.

## Как продолжить в новом чате
1. Создать новый токен, выдать его ассистенту. Клонировать `wip-drivetrain` (код ниже) и сверить с `wip-driving`.
2. `cd ror-parser && bash build_parser_test.sh` (нужны apt: g++, libogre-1.12-dev, libfmt-dev, libois-dev, angelscript-dev; интернет для клона RoR).
3. Файл мода (`accord23.zip`) пользователь присылает отдельно; в репозиторий его класть нельзя (лицензия).
4. Из `ror-app/host_test.cpp` можно получить кадры интерфейса на ПК (Mesa: libegl-dev, libgles2-mesa-dev).
