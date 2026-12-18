// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
// example: SCX0022
#include <string>
#include <string_view>
void name(const std::string &s, std::string_view &out) { out = s; }
