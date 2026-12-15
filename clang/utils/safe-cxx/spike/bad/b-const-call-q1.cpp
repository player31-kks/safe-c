// expect: a std::function target that can change its own state when called through const
// std::function::operator() is const but runs a mutable lambda; the lambda reaches its own
// std::function through a const parameter and re-enters, reallocating its captured vector
#include <functional>
#include <vector>
#include <cstdio>
struct Self {
  std::function<int(const Self &, int)> f;
};
int main() {
  Self s{[v = std::vector<int>(4, 1)](const Self &self, int depth) mutable -> int {
    if (depth > 0) {
      v.assign(1000, 2);
      v.shrink_to_fit();
      return 0;
    }
    int &r = v[0];
    self.f(self, 1);
    r = 5;
    return r;
  }};
  std::printf("%d\n", s.f(s, 0));
}
