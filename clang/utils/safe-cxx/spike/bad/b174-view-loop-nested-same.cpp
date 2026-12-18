// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// Nested loops over one container: the inner loop's element is the outer
// loop's on one pass.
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
  printf("%d\n", views[1][0].children[0].value);
}
int main() {
  std::vector<std::vector<Node>> g(1, std::vector<Node>(1));
  g[0][0].children.reserve(65536);
  g[0][0].children.resize(1);
  for (auto &a : g)
    for (auto &b : g) {
      Views views;
      views.push_back(std::span<Node>(a));
      views.push_back(std::span<Node>(b));
      visit(views);
    }
}
