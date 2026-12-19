// expect: 'a.begin()' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'a.begin()' refers to [SCX0001]
// A binary transform over its own first input still reads a second range,
// here shorter than the first.
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> a(8, 1), b(2, 1);
  std::transform(a.begin(), a.end(), b.begin(), a.begin(),
                 [](int x, int y) { return x + y; });
  return a[0];
}
