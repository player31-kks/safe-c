// expect: 'v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v' refers to [SCX0001]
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
  for (int i = 0; i < 5; i++)
    v.push_back(i);
  std::ranges::transform(v, std::back_inserter(v), [](int x) { return x + 1; });
  printf("%zu %zu\n", v.size(), s.size());
}
