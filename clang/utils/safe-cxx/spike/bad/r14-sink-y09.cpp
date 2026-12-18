// expect: 's' overlaps another argument the call can write through; the write could change or free what 's' refers to [SCX0001]
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
int main() {
  std::vector<int> v{5};
  std::vector<int> w(100, 3);
  std::string s(40, 'a');
  std::string t(100, 'b');
  std::ranges::copy(s, std::back_inserter(s));
  printf("%zu %zu\n", v.size(), s.size());
}
