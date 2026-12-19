#pragma once
#include <string>
namespace MyGUI {
struct UString { UString(const char* = "") {} UString(std::string const&) {} };
struct IntSize { int width=0, height=0; IntSize(int w=0, int h=0):width(w),height(h){} };
}
