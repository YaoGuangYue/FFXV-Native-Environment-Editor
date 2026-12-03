#pragma once
#include <string>
namespace ffxv::ui_names {
bool hasChineseParameterName(const char* raw);
std::string parameter(const char* raw,int language);
std::string family(const char* raw,int language);
}
