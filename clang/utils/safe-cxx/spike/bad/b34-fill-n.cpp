// expect: 'fill_n' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
void f() {
  std::vector<int> v(2);
  std::fill_n(v.data(), 100, 0);
}
