// expect: temporary object does not live long enough
// The frame keeps the reference parameter, not a copy: the temporary string
// is gone before the first resume.
#include <safe/generator.hpp>
#include <string>
safe::generator<char> chars(const std::string &s) {
  for (char c : s)
    co_yield c;
}
int main() {
  auto g = chars(std::string(40, 'x'));
  int n = 0;
  for (char c : g)
    n += c;
  return n == 0;
}
