// expect: 'sp[3]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'sp[3]' refers to [SCX0001]
#include <span>
#include <vector>
void f(std::vector<int> &v, const int &x) {
  v.assign(1000, 0);
  v[0] = x;
}
int main() {
  std::vector<int> v(10, 1);
  std::span<int> sp(v);
  f(v, sp[3]);
  return v[0];
}
