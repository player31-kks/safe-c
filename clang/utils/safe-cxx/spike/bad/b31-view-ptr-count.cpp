// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
char f() {
  std::string s = "ab";
  std::string_view sv(s.c_str(), 1000);
  return sv[500];
}
