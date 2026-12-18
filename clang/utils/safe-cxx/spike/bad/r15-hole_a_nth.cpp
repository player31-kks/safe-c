// expect: std::nth_element may call the callable with the same element as both arguments, and the callable takes writable references; two writable views of one element are not allowed [SCX0031]
// nth_element compares the nth element with itself; the comparator takes two
// mutable references, so a and b alias and r dangles after a.clear().
#include <algorithm>
#include <cstdio>
#include <vector>
int main() {
  std::vector<std::vector<int>> v(9, std::vector<int>(4, 1));
  std::nth_element(v.begin(), v.begin(), v.end(),
                   [](std::vector<int> &a, std::vector<int> &b) {
                     const int &r = b.at(0);
                     a.clear();
                     a.shrink_to_fit();
                     std::vector<int> reuse(4, 77);
                     int x = r;
                     a.assign(4, x);
                     return false;
                   });
  printf("%d\n", v[0][0]);
}
