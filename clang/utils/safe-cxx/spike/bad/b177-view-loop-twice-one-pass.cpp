// expect: a view that overlaps one already in the container
// The loop variable viewed twice in one pass: both views are one element.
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
  Views views;
  for (auto &x : g) {
    views.push_back(std::span<Node>(x));
    views.push_back(std::span<Node>(x));
  }
  visit(views);
}
