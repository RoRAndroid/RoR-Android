#pragma once
#include <string>
namespace rapidjson {
class Value {
public:
    bool IsObject() const { return false; }
    bool IsArray() const { return false; }
    bool IsNull() const { return true; }
    bool IsBool() const { return false; }
    bool IsInt() const { return false; }
    bool IsFloat() const { return false; }
    bool IsNumber() const { return false; }
    bool IsString() const { return false; }
    bool HasMember(const char*) const { return false; }
    const Value& operator[](const char*) const { static Value v; return v; }
    const Value& operator[](size_t) const { static Value v; return v; }
    size_t Size() const { return 0; }
    bool GetBool() const { return false; }
    int GetInt() const { return 0; }
    float GetFloat() const { return 0.f; }
    double GetDouble() const { return 0.0; }
    const char* GetString() const { return ""; }
};
class Document : public Value {};
} // namespace rapidjson
