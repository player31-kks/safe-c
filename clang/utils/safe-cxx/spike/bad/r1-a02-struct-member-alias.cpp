// expect: 's.v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 's.v' refers to [SCX0001]
#include <vector>
struct S {
  std::vector<int> v;
};
void g(S &s, std::vector<int> &w) {
  const int &r = w[0];
  s.v.resize(1000);
  int x = r;
  (void)x;
}
int main() {
  S s;
  s.v.push_back(1);
  g(s, s.v);
}
