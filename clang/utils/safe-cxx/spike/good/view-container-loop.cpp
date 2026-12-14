// A range-for visits a different element on each pass, so writable views of
// the loop variable (or of a part of it) gathered in a loop do not overlap,
// and a callee may write through one while it reads another.
// run:
#include <array>
#include <cstdio>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;

int visit(Views views) {
  views[0][0].children.reserve(views[0][0].children.capacity() + 1);
  return views[1][0].value;
}

int groups(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &x : g)
    views.push_back(std::span<Node>(x));
  return visit(views);
}

int children(std::vector<Node> &nodes) {
  Views views;
  for (auto &n : nodes)
    views.push_back(std::span<Node>(n.children));
  return visit(views);
}

int fixed(std::array<std::vector<Node>, 3> &a) {
  Views views;
  for (std::vector<Node> &x : a)
    views.push_back(std::span<Node>(x));
  return visit(views);
}

int grid(std::vector<std::vector<std::vector<Node>>> &rows) {
  Views views;
  for (auto &row : rows)
    for (auto &cell : row)
      views.push_back(std::span<Node>(cell));
  return visit(views);
}

int main() {
  std::vector<std::vector<Node>> g(2, std::vector<Node>(1));
  std::vector<Node> nodes(2);
  for (auto &n : nodes)
    n.children.resize(1);
  std::array<std::vector<Node>, 3> a;
  for (auto &x : a)
    x.resize(1);
  std::vector<std::vector<std::vector<Node>>> rows(
      2, std::vector<std::vector<Node>>(2, std::vector<Node>(1)));
  std::printf("%d\n", groups(g) + children(nodes) + fixed(a) + grid(rows));
}
