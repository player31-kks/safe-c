// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>

struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;

void visit(Views views) {
  auto& children = views[0][0].children;
  children.reserve(children.capacity() + 1);

  // The second span still points into the freed buffer.
  printf("%d\n", views[1][0].value);
}

int main() {
  std::array<Node, 1> roots;

  // A large allocation makes glibc likely to unmap the old buffer on free.
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);

  Views views;
  views.push_back(std::span<Node>(roots));
  views.push_back(std::span<Node>(roots[0].children));
  visit(views);
}

