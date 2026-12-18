// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// An unnamed array of two overlapping spans handed to a library algorithm:
// the library passes both to the callback, which frees what the other reads.
#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
int main() {
  std::array<Node, 1> roots;
  roots[0].children.resize(1);
  bool r = std::ranges::is_sorted(
      std::array<std::span<Node>, 2>{std::span<Node>(roots),
                                     std::span<Node>(roots[0].children)},
      [](std::span<Node> child, std::span<Node> root) {
        root[0].children.clear();
        root[0].children.shrink_to_fit();
        return child[0].value == 42;
      });
  printf("%d\n", r);
}
