// expect: std::nth_element may call '[](S &a, S &b) { return bad(a, b); }' with the same element as both arguments, and '[](S &a, S &b) { return bad(a, b); }' takes writable references; two writable views of one element are not allowed [SCX0031]
#include <algorithm>
#include <cstdio>
#include <deque>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = {1, 2, 3};
  int k = 0;
};
inline bool bad(S &a, S &b) {
  const int &r = b.v[0];
  a.v.clear();
  a.v.shrink_to_fit();
  std::vector<int> big(1, 77);
  int x = r;
  a.v = {1, 2, 3};
  if (x == 77)
    printf("read freed memory: %d\n", x);
  return a.k < b.k;
}

#include <array>
#include <numeric>
int main() {
  std::vector<S> v(9);
  std::nth_element(v.begin(), v.begin() + 4, v.end(),
                   [](S &a, S &b) { return bad(a, b); });
}
