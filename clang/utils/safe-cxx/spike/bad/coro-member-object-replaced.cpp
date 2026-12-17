// expect: 'c' is later invalidated
// A member coroutine's frame keeps this: replacing the object frees the
// vector the frame is iterating.
#include <safe/generator.hpp>
#include <string>
#include <vector>
struct Names {
  std::vector<std::string> all{std::string(40, 'a'), std::string(40, 'b')};
  safe::generator<std::string> each() const {
    for (const std::string &s : all)
      co_yield s;
  }
};
int main() {
  Names c;
  auto g = c.each();
  auto it = g.begin();
  c = Names{};
  ++it;
  return (*it)[0] == 0;
}
