// expect: 'sp[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'sp[0]' refers to [SCX0001]
#include <span>
#include <vector>
int main() {
  std::vector<int> v(10, 1);
  std::span<int> sp(v);
  v.assign(1000, sp[0]);
  return v[999];
}
