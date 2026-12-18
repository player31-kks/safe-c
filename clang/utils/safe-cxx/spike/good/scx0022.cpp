// example: SCX0022
#include <string>
#include <string_view>
std::string_view name(const std::string &s [[clang::lifetimebound]]) { return s; }
