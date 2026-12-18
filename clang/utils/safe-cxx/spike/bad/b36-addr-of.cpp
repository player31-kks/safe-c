// expect: raw pointer passed to unchecked library function 'strlen'; it may read or write past the end of the buffer [SCX0030]
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
size_t f() {
  char c = 'a';
  return std::strlen(&c);
}
