// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// Merge point: a store of a view into an element of a value that already
// holds one.
#include <array>
#include <cstdio>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

void g(std::span<std::span<Node>> t) {
  t[0][0].children.reserve(65536);
  printf("%d\n", t[1][0].value);
}

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  std::array<std::span<Node>, 2> t;
  t[0] = std::span<Node>(roots);
  t[1] = std::span<Node>(roots[0].children);
  g(t);
}
