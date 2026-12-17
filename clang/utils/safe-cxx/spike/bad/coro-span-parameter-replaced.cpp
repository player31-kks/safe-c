// expect: the range-for loop's iterator points into 'v'
// A read-only view parameter is a borrow the frame keeps.
#include <safe/generator.hpp>
#include <span>
#include <string>
#include <vector>
safe::generator<char> firsts(std::span<const std::string> s) {
  for (const std::string &x : s)
    co_yield x[0];
}
int main() {
  std::vector<std::string> v{std::string(40, 'a'), std::string(40, 'b')};
  auto g = firsts(v);
  v = {};
  int n = 0;
  for (char c : g)
    n += c;
  return n == 0;
}
