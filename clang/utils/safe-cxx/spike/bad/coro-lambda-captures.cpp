// expect: a coroutine lambda with captures
// The frame points at the closure, a temporary destroyed at the end of the
// statement that made the generator: the captured string is freed.
#include <safe/generator.hpp>
#include <string>
int main() {
  std::string s(40, 'x');
  auto g = [s]() -> safe::generator<char> {
    for (char c : s)
      co_yield c;
  }();
  int n = 0;
  for (char c : g)
    n += c;
  return n == 0;
}
