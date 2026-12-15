// expect: a std::function target that can change its own state when called through const
// same hole with a named function-object class (non-const operator()) instead of a mutable lambda
#include <functional>
#include <vector>
#include <cstdio>
struct Self;
struct Grow {
  Grow() : v(4, 1) {}
  std::vector<int> v;
  int operator()(const Self &self, int depth);
};
struct Self {
  std::function<int(const Self &, int)> f;
};
int Grow::operator()(const Self &self, int depth) {
  if (depth > 0) {
    v.assign(1000, 2);
    v.shrink_to_fit();
    return 0;
  }
  int &r = v[0];
  self.f(self, 1);
  r = 5;
  return r;
}
int main() {
  Self s{Grow()};
  std::printf("%d\n", s.f(s, 0));
}
