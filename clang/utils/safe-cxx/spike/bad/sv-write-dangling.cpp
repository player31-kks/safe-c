// expect: does not live long enough
// The string is gone when the view is written.
#include <ostream>
#include <string>
#include <string_view>
void put(std::ostream &o) { std::string_view v; { std::string s(40, (char)97); v = s; } o.write(v.data(), v.size()); }
