// expect: 'v' is later invalidated
// The generator's frame iterates the caller's vector: replacing it while the
// generator lives frees the strings the frame still reads.
#include <safe/generator.hpp>
#include <string>
#include <vector>
safe::generator<std::string> upper(const std::vector<std::string> &v) {
  for (const std::string &s : v) {
    std::string u = s;
    for (char &c : u)
      c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
    co_yield u;
  }
}
int main() {
  std::vector<std::string> v{std::string(40, 'a'), std::string(40, 'b')};
  auto g = upper(v);
  auto it = g.begin();
  v = std::vector<std::string>{};
  ++it;
  return (*it)[0] == 0;
}
