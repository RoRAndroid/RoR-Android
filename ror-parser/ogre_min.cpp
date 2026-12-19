/*
    Portions derived from OGRE (https://www.ogre3d.org/)
    Copyright (c) 2000-2013 Torus Knot Software Ltd (MIT License)
    Adapted & modified for RoR Android (GNU GPL v3 or later), 2025-2026.
*/

// Реализация тех немногих функций OGRE (MIT-лицензия, OGRECave/ogre), которые
// нужны парсеру RigDef. Это позволяет собирать приложение без сборки OGRE.
#include <OgreString.h>
#include <OgreStringConverter.h>
#include <OgreException.h>
#include <OgreDataStream.h>
#include <OgreVector.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cerrno>

namespace Ogre {

const Vector3 VectorBase<3, float>::ZERO(0, 0, 0);

void StringUtil::trim(String& str, bool left, bool right)
{
    static const String delims = " \t\r\n";
    if (right) str.erase(str.find_last_not_of(delims) + 1);
    if (left) str.erase(0, str.find_first_not_of(delims));
}

std::vector<String> StringUtil::split(const String& str, const String& delims, unsigned int maxSplits, bool preserveDelims)
{
    std::vector<String> ret;
    unsigned int numSplits = 0;
    size_t start = 0, pos;
    do
    {
        pos = str.find_first_of(delims, start);
        if (pos == start)
        {
            if (preserveDelims) ret.push_back(str.substr(start, 1));
            start = pos + 1;
        }
        else if (pos == String::npos || (maxSplits && numSplits == maxSplits))
        {
            ret.push_back(str.substr(start));
            break;
        }
        else
        {
            ret.push_back(str.substr(start, pos - start));
            if (preserveDelims) ret.push_back(str.substr(pos, 1));
            start = pos + 1;
        }
        start = str.find_first_not_of(delims, start);
        ++numSplits;
    } while (pos != String::npos);
    return ret;
}

void StringUtil::toLowerCase(String& s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); }); }
void StringUtil::toUpperCase(String& s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::toupper(c); }); }

bool StringUtil::startsWith(const String& str, const String& pattern, bool lowerCase)
{
    size_t thisLen = str.length(), patternLen = pattern.length();
    if (thisLen < patternLen || patternLen == 0) return false;
    String startOfThis = str.substr(0, patternLen);
    String pat = pattern;
    if (lowerCase) { toLowerCase(startOfThis); toLowerCase(pat); }
    return startOfThis == pat;
}

bool StringConverter::parse(const String& v, float& ret)
{
    char* end = nullptr; errno = 0;
    float f = std::strtof(v.c_str(), &end);
    if (end == v.c_str()) return false;
    ret = f; return true;
}
bool StringConverter::parse(const String& v, int& ret)
{
    char* end = nullptr; errno = 0;
    long l = std::strtol(v.c_str(), &end, 10);
    if (end == v.c_str()) return false;
    ret = (int)l; return true;
}
bool StringConverter::parse(const String& v, bool& ret)
{
    String s = v; StringUtil::toLowerCase(s);
    if (s == "true" || s == "yes" || s == "1" || s == "on") { ret = true; return true; }
    if (s == "false" || s == "no" || s == "0" || s == "off") { ret = false; return true; }
    return false;
}

Exception::Exception(int num, const String& desc, const String& src)
    : line(0), typeName("Exception"), description(desc), source(src), file("") { (void)num; }
Exception::Exception(int num, const String& desc, const String& src, const char* type, const char* f, long l)
    : line(l), typeName(type), description(desc), source(src), file(f) { (void)num; }
Exception::Exception(const Exception& rhs)
    : line(rhs.line), typeName(rhs.typeName), description(rhs.description), source(rhs.source), file(rhs.file) {}
const String& Exception::getFullDescription() const
{
    if (fullDesc.empty())
        fullDesc = String("OGRE EXCEPTION: ") + description + " in " + source + " at " + (file ? file : "") + ":" + std::to_string(line);
    return fullDesc;
}

// Базовые методы DataStream (ключевые функции vtable): MemStream переопределяет их,
// но vtable базового класса всё равно должен существовать.
size_t DataStream::readLine(char* buf, size_t maxCount, const String& delim)
{
    size_t n = 0; char c;
    while (n < maxCount && read(&c, 1) == 1) { if (delim.find(c) != String::npos) break; buf[n++] = c; }
    if (n > 0 && buf[n - 1] == '\r') n--;
    if (n < maxCount) buf[n] = 0;
    return n;
}
String DataStream::getLine(bool trimAfter)
{
    String s; char c;
    while (read(&c, 1) == 1) { if (c == '\n') break; s.push_back(c); }
    if (trimAfter) StringUtil::trim(s);
    return s;
}
String DataStream::getAsString()
{
    String s; char c;
    while (read(&c, 1) == 1) s.push_back(c);
    return s;
}
size_t DataStream::skipLine(const String& delim)
{
    size_t n = 0; char c;
    while (read(&c, 1) == 1) { n++; if (delim.find(c) != String::npos) break; }
    return n;
}

} // namespace Ogre
