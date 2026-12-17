// expect: temporary object does not live long enough
// A member task keeps *this; the object is a temporary gone before the task
// runs.
#include <safe/task.hpp>
#include <string>
struct Doc {
  std::string text;
  safe::task<std::size_t> length() const { co_return text.size(); }
};
int main() {
  auto t = Doc{std::string(40, 'x')}.length();
  return safe::sync_wait(t) == 40 ? 0 : 1;
}
