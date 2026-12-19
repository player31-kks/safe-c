// expect: 'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::span<Node>(roots[0].children)' refers to [SCX0001]
// Merge point: a call. The container argument already holds a view of roots;
// the other argument views roots[0].children. f grows one and reads the other.
#include <cstdio>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

void f(std::vector<std::span<Node>> vs, std::span<Node> b) {
  vs[0][0].children.reserve(65536);
  printf("%d\n", b[0].value);
}

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  std::vector<std::span<Node>> vs;
  vs.push_back(std::span<Node>(roots));
  f(vs, std::span<Node>(roots[0].children));
}
