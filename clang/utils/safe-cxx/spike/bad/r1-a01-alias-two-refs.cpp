// expect: 'v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v' refers to [SCX0001]
#include <vector>
void f(std::vector<int> &a, std::vector<int> &b) {
  int &r = a[0];
  b.push_back(1);
  b.resize(1000);
  r = 5;
}
int main() {
  std::vector<int> v{1};
  f(v, v);
}
