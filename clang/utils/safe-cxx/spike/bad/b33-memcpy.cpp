// expect: 'memcpy' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
void f(std::vector<char> &d, const std::string &s) {
  std::memcpy(d.data(), s.c_str(), 100);
}
