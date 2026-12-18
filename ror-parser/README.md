# ror-parser: проверка парсера файлов техники Rigs of Rods

Собирает **настоящий** парсер `RigDef` из исходников Rigs of Rods (без правок
исходников RoR) и прогоняет через него `.truck` файлы. Игровые заголовки,
которые парсер подтягивает «по пути», заменены крошечными заглушками из `shim/`,
плюс `stubs.cpp` с парой глобальных объектов.

Состав: `driver.cpp` считает узлы и балки; `mini_spawner.cpp` и `mini_rig.h` собирают
из разобранного файла модель машины и гоняют физику (`rigsim_test.cpp`).

Запуск (Ubuntu/Debian, нужны пакеты):

    sudo apt install g++ libogre-1.12-dev libfmt-dev angelscript-dev libois-dev
    ./build_parser_test.sh путь/к/машине.truck

Лицензия: GPLv3 (производные от Rigs of Rods). Файлы модов сюда не кладите:
у многих модов запрещено распространение.
