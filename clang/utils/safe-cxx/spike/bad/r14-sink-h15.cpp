// expect: this argument overlaps another argument the call can write through; the write could change or free what this argument refers to [SCX0001]
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <numeric>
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
  std::transform(t.begin(), t.end(), std::back_inserter(s),
                 [sv = std::string_view(s)](char x) { return sv[0]; });
  printf("%zu %zu\n", v.size(), s.size());
}
