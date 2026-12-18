// expect: std::equal may call the callable with the same element as both arguments, and the callable takes writable references; two writable views of one element are not allowed [SCX0031]
// Two iterator ranges over the same vector are not checked against each other,
// so the predicate gets the same element twice as two mutable references.
#include <algorithm>
#include <cstdio>
#include <vector>
int main() {
  std::vector<std::vector<int>> v(3, std::vector<int>(4, 1));
  auto &w = v;
  bool eq = std::ranges::equal(v.begin(), v.end(), w.begin(), w.end(),
                               [](std::vector<int> &a, std::vector<int> &b) {
                                 const int &r = b.at(0);
                                 a.clear();
                                 a.shrink_to_fit();
                                 std::vector<int> reuse(4, 77);
                                 int x = r;
                                 a.assign(4, x);
                                 return true;
                               });
  printf("%d %d\n", eq, v[0][0]);
}
