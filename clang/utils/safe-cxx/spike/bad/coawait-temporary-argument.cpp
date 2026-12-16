// expect: temporary object does not live long enough
// The task keeps the reference parameter, not a copy, and does not start
// until it is awaited: the temporary string is gone by then.
#include <safe/task.hpp>
#include <string>
safe::task<std::size_t> length(const std::string &s) { co_return s.size(); }
int main() {
  auto t = length(std::string(40, 'x'));
  return safe::sync_wait(t) == 40 ? 0 : 1;
}
