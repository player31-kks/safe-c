// expect: a non-const member coroutine
// The body grows the member vector at the next resume, while the caller
// holds a reference into the old buffer.
#include <safe/generator.hpp>
#include <vector>
struct Bag {
  std::vector<int> v{7};
  safe::generator<int> fill() {
    co_yield 0;
    for (int i = 0; i < 100; ++i)
      v.push_back(i);
    co_yield 1;
  }
};
int main() {
  Bag b;
  auto g = b.fill();
  auto it = g.begin();
  const int &r = b.v[0];
  ++it;
  return r == 7 ? 0 : 1;
}
