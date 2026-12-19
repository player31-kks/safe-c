// expect: 'v2' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v2' refers to [SCX0001]
#include <cstdio>
#include <span>
#include <vector>
struct Node { std::vector<Node> children; int value = 42; };
using Views = std::vector<std::span<Node>>;
void b(Views x, Views y) {
  x[0][0].children.reserve(x[0][0].children.capacity() + 1);
  std::printf("%d\n", y[0][0].value);
}
void c(Views x, std::span<Node> y) {
  x[0][0].children.reserve(x[0][0].children.capacity() + 1);
  std::printf("%d\n", y[0].value);
}
int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  Views v1, v2;
  v1.push_back(std::span<Node>(roots));
  v2.push_back(std::span<Node>(roots[0].children));
  b(v1, v2);
  c(v1, std::span<Node>(roots[0].children));
}
