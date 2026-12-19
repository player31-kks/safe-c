// expect: '&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what '&' refers to [SCX0001]
// A lambda given to an algorithm grows the vector the algorithm walks.
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v(4);
  std::ranges::for_each(v, [&](int x) { v.push_back(x); });
}
