// expect: 'w' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'w' refers to [SCX0001]
#include <algorithm>
#include <iterator>
#include <vector>
void f(std::vector<int> &w) {
  std::copy(w.begin(), w.end(), std::back_inserter(w));
}
