// expect: 'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::span<Node>(roots[0].children)' refers to [SCX0001]
// Merge point: a call building a library value that holds two views.
#include <cstdio>
#include <span>
#include <utility>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

template <class T> void g(T &&p) {
  p.first[0].children.reserve(65536);
  printf("%d\n", p.second[0].value);
}

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  g(std::make_pair(std::span<Node>(roots), std::span<Node>(roots[0].children)));
}
