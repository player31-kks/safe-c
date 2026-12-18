// expect: std::nth_element may call '[](auto &...xs) { return cmpf(xs...); }' with the same element as both arguments, and '[](auto &...xs) { return cmpf(xs...); }' takes writable views; two writable views of one element are not allowed [SCX0031]
#include <algorithm>
#include <cstdio>
#include <vector>
struct T {
  std::vector<int> d;
  int k = 0;
};
inline bool body(T &a, T &b) {
  if (a.d.empty() || b.d.empty())
    return a.k < b.k;
  int &x = b.d[20];
  a.d = std::vector<int>(40, 3);
  std::vector<int> g(40, 5);
  x = 7;
  return a.k < b.k;
}
std::vector<T> mkv() {
  std::vector<T> v;
  for (int i = 0; i < 64; i++)
    v.push_back(T{std::vector<int>(40, 1), (i * 37) % 64});
  return v;
}
template <class... A> bool cmpf(A &...a) { return body(a...); }
int main() {
  auto v = mkv();
  std::nth_element(v.begin(), v.begin() + 20, v.end(),
                   [](auto &...xs) { return cmpf(xs...); });
  printf("%d\n", v[0].k);
}
