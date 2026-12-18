// expect: field 'n' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <array>
#include <memory>
#include <vector>
struct S {
  int n;
  std::vector<int> v;
  S() : n(peek()), v(10, 1) {}
  int peek() {
    v.push_back(7);
    return v.back();
  }
};
int main() {
  {
    auto j = std::make_unique<std::array<long, 4>>();
    j->fill(0x41414141L);
  }
  auto s = std::make_unique<S>();
  return s->n + (int)s->v.size();
}
