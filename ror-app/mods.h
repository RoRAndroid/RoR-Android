// mods.h — поиск модов (.zip и отдельные файлы машин) в папках.
#pragma once
#include <string>
#include <vector>

struct ModEntry
{
    std::string label;    // что показывать в списке: "accord23.zip / accord.truck"
    std::string source;   // путь к .zip или к самому файлу
    std::string inner;    // имя файла внутри .zip (пусто для обычного файла)
};

struct ScanResult
{
    std::vector<ModEntry> entries;
    int zips = 0;              // сколько архивов найдено
    int zips_without_cars = 0; // архивов без файлов машин
    std::string note;          // замечания (например, папка не читается)
};

// Расширения файлов машин RoR, которые мы умеем пробовать запускать.
bool IsVehicleFile(const std::string& name);

ScanResult ScanMods(const std::vector<std::string>& dirs);
bool ReadModEntry(const ModEntry& e, std::string& data, std::string& error);
bool MakeDirs(const std::string& path);   // mkdir -p
