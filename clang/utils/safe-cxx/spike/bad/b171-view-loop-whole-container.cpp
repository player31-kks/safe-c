// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A view of the container itself, taken in a loop over it, overlaps the views
// of its elements: the callee grows an element through one and reads it
// through the other.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;
void visit(Views views) {
  auto &c = views[0][0].children;
  c.reserve(c.capacity() + 65536);
  printf("%d\n", views[1][0].value);
}
int main() {
  std::vector<Node> nodes(1);
  nodes[0].children.reserve(65536);
  nodes[0].children.resize(1);
  Views views;
  views.push_back(std::span<Node>(nodes));
  for (auto &n : nodes)
    views.push_back(std::span<Node>(n.children));
  visit(views);
}
