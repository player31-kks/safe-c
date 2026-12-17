// expect: a coroutine parameter it can write through
// Merge point: a coroutine frame. It may hold only parameters that cannot
// write, so no two of them can conflict while it is suspended.
#include <safe/task.hpp>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

safe::task<int> t(std::span<Node> a, std::span<Node> b) {
  a[0].children.reserve(65536);
  co_return b[0].value;
}

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  return safe::sync_wait(
      t(std::span<Node>(roots), std::span<Node>(roots[0].children)));
}
