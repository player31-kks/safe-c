// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <vector>
struct T {
  std::vector<int> a;
  void f(T &o) { std::sort(a.begin(), o.a.end()); }
};
int main() { T t, u; t.f(u); return 0; }
