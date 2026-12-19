// expect: this argument overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what this argument refers to [SCX0001]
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
                 [&c = std::as_const(s).front()](char x) { return c; });
  printf("%zu %zu\n", v.size(), s.size());
}
