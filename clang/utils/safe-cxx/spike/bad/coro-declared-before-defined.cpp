// expect: temporary object does not live long enough
// main is checked before the coroutine's body is seen: its result type, which
// has a promise_type, is what makes the result borrow the argument.
#include <safe/generator.hpp>
#include <string>
safe::generator<char> chars(const std::string &s);
int main() {
  auto g = chars(std::string(40, 'x'));
  int n = 0;
  for (char c : g)
    n += c;
  return n == 0;
}
safe::generator<char> chars(const std::string &s) {
  for (char c : s)
    co_yield c;
}
