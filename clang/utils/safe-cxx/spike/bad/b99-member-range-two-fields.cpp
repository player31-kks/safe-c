// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <vector>
struct T {
  std::vector<int> a, b;
  void f() { std::sort(a.begin(), b.end()); }
};
int main() { T t; t.f(); return 0; }
