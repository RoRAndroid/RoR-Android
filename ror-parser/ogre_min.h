/*
    Portions derived from OGRE (https://www.ogre3d.org/)
    Copyright (c) 2000-2013 Torus Knot Software Ltd (MIT License)
    Adapted & modified for RoR Android (GNU GPL v3 or later), 2025-2026.
*/

// Минимальная замена libOgreMain: парсеру RoR нужны только заголовки OGRE
// и около десятка функций. Их реализация лежит в ogre_min.cpp.
#pragma once
#include <OgreString.h>
#include <OgreDataStream.h>
#include <cstring>
#include <string>

// Поток данных в памяти (копирует содержимое). Вместо Ogre::MemoryDataStream.
class MemStream : public Ogre::DataStream
{
public:
    MemStream(const std::string& name, const char* data, size_t size)
        : Ogre::DataStream(name, Ogre::DataStream::READ), buf_(data, size), pos_(0) { mSize = size; }
    size_t read(void* out, size_t count) override
    {
        size_t n = std::min(count, buf_.size() - pos_);
        std::memcpy(out, buf_.data() + pos_, n); pos_ += n; return n;
    }
    size_t readLine(char* out, size_t maxCount, const std::string& delim = "\n") override
    {
        size_t n = 0;
        while (pos_ < buf_.size() && n < maxCount)
        {
            char c = buf_[pos_++];
            if (delim.find(c) != std::string::npos) break;
            out[n++] = c;
        }
        if (n > 0 && out[n - 1] == '\r') n--;   // как в OGRE: срезать CR от CR/LF
        if (n < maxCount) out[n] = 0;
        return n;
    }
    std::string getLine(bool trimAfter = true) override
    {
        std::string s;
        while (pos_ < buf_.size()) { char c = buf_[pos_++]; if (c == '\n') break; s.push_back(c); }
        if (trimAfter) Ogre::StringUtil::trim(s);
        return s;
    }
    std::string getAsString() override { std::string s = buf_.substr(pos_); pos_ = buf_.size(); return s; }
    size_t skipLine(const std::string& delim = "\n") override
    {
        size_t n = 0;
        while (pos_ < buf_.size()) { char c = buf_[pos_++]; n++; if (delim.find(c) != std::string::npos) break; }
        return n;
    }
    void skip(long count) override { long p = (long)pos_ + count; pos_ = p < 0 ? 0 : (size_t)p > buf_.size() ? buf_.size() : (size_t)p; }
    void seek(size_t pos) override { pos_ = pos > buf_.size() ? buf_.size() : pos; }
    size_t tell() const override { return pos_; }
    bool eof() const override { return pos_ >= buf_.size(); }
    void close() override {}
private:
    std::string buf_;
    size_t pos_;
};
