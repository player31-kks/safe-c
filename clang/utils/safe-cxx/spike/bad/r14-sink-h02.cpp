// expect: this argument overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what this argument refers to [SCX0001]
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <numeric>
#include <span>
#include <utility>
#include <vector>
int main() {
  std::vector<int> v{5};
  std::vector<int> w(100, 3);
  std::transform(w.begin(), w.end(), std::back_inserter(v),
                 [&e = std::as_const(v[0])](int x) { return e + x; });
  printf("%zu\n", v.size());
}
