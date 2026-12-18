// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// Appending a container's own views to itself holds each of them twice.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;
void visit(Views views) {
  views[0][0].children.reserve(views[0][0].children.capacity() + 1);
  printf("%d\n", views[1][0].children[0].value);
}
void twice(Views views, Views more) {
  more.append_range(views);
  more.append_range(views);
  visit(more);
}
int main() {
  std::vector<Node> roots(1);
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  Views views;
  views.push_back(std::span<Node>(roots));
  twice(views, Views());
}
