// run:
// Tasks awaiting tasks, run with sync_wait: results by value, an exception
// out of a co_await, a long chain of awaits, a member task.
#include <safe/task.hpp>
#include <stdexcept>
#include <string>
#include <vector>
safe::task<std::size_t> length(const std::string &s) { co_return s.size(); }
safe::task<void> nothing() { co_return; }
safe::task<std::size_t> twice(const std::string &s) {
  std::size_t a = co_await length(s);
  co_await nothing();
  auto t = length(s);
  std::size_t b = co_await t;
  co_return a + b;
}
safe::task<int> fails() {
  throw std::runtime_error("no");
  co_return 1;
}
safe::task<int> recovers() {
  try {
    co_return co_await fails();
  } catch (const std::runtime_error &) {
    co_return 7;
  }
}
safe::task<long> depth(int n) {
  if (n == 0)
    co_return 0;
  co_return 1 + co_await depth(n - 1);
}
struct Lines {
  std::vector<std::string> lines;
  safe::task<std::size_t> total() const {
    std::size_t n = 0;
    for (std::size_t i = 0; i < lines.size(); ++i)
      n += co_await length(lines[i]);
    co_return n;
  }
};
int main() {
  std::string s("hello");
  Lines l;
  l.lines.push_back("ab");
  l.lines.push_back("cde");
  bool ok = safe::sync_wait(twice(s)) == 10 && safe::sync_wait(recovers()) == 7 &&
            safe::sync_wait(depth(100000)) == 100000 && safe::sync_wait(l.total()) == 5;
  return ok ? 0 : 1;
}
