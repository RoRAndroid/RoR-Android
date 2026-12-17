// i18n.h — простая двуязычная локализация EN / RU.
#pragma once
#include <string>

inline std::string TrStr(bool ru, const char* en, const char* ruTxt)
{
    return std::string(ru ? ruTxt : en);
}
