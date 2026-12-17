// expect: does not live long enough
// The generator is a temporary: its frame is freed at the end of the
// statement, and the iterator still points into it.
#include <safe/generator.hpp>
#include <string>
safe::generator<std::string> words() {
  std::string w(40, 'w');
  co_yield w;
}
int main() {
  auto it = words().begin();
  return (*it)[0] == 'w' ? 0 : 1;
}
