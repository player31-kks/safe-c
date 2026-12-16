// expect: a coroutine parameter it can write through
// The body grows the vector at the next resume, while the caller still holds
// a reference into the old buffer.
#include <safe/generator.hpp>
#include <vector>
safe::generator<int> grow(std::vector<int> &v) {
  co_yield 0;
  for (int i = 0; i < 100; ++i)
    v.push_back(i);
  co_yield 1;
}
int main() {
  std::vector<int> v{7};
  auto g = grow(v);
  auto it = g.begin();
  const int &r = v[0];
  ++it;
  return r == 7 ? 0 : 1;
}
