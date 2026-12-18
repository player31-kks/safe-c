// expect: field 'n' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <array>
#include <memory>
#include <vector>
struct S {
  int n;
  std::unique_ptr<std::vector<int>> p;
  S() : n(peek()), p(std::make_unique<std::vector<int>>(10, 1)) {}
  int peek() const { return p ? (int)p->size() : -1; }
};
int main() {
  {
    auto j = std::make_unique<std::array<long, 2>>();
    j->fill(0x41414141L);
  }
  auto s = std::make_unique<S>();
  return s->n;
}
