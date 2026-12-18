// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A container of overlapping spans returned from a function and used unnamed.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
#include <algorithm>
std::array<std::span<Node>, 2> mk(std::array<Node, 1> &roots) {
  return std::array<std::span<Node>, 2>{std::span<Node>(roots),
                                        std::span<Node>(roots[0].children)};
}
int main() {
  std::array<Node, 1> roots;
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  bool r = std::ranges::is_sorted(mk(roots), [](std::span<Node> a, std::span<Node> b) {
    b[0].children.reserve(b[0].children.capacity() + 1);
    return a[0].value == 42;
  });
  printf("%d\n", r);
}
