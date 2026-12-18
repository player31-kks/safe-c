// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A container of a checked view class whose field is a writable span:
// copies of one view overlap the same way spans do.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
struct [[gsl::Pointer]] NodeView {
  std::span<Node> s;
  NodeView(std::span<Node> s) : s(s) {}
  Node &at(std::size_t i) const { return s[i]; }
  NodeView kids(std::size_t i) const { return NodeView(std::span<Node>(s[i].children)); }
};
using Views = std::vector<NodeView>;
void visit(Views views) {
  auto &children = views[0].at(0).children;
  children.reserve(children.capacity() + 1);
  printf("%d\n", views[1].at(0).value);
}
void v1(std::array<Node, 1> &roots) {
  NodeView a{std::span<Node>(roots)};
  Views views;
  views.push_back(a);
  views.push_back(a.kids(0));
  visit(views);
}
void v2(std::array<Node, 1> &roots) {
  std::span<Node> s(roots);
  Views views;
  views.push_back(NodeView(s));
  views.push_back(NodeView(s));
  visit(views);
}
void v3(std::array<Node, 1> &roots) {
  NodeView a{std::span<Node>(roots)};
  Views views(2, a);
  visit(views);
}
void v4(std::array<Node, 1> &roots) {
  NodeView a{std::span<Node>(roots)};
  NodeView b = a.kids(0);
  Views views;
  views.push_back(b);
  views.push_back(a);
  visit(views);
}
int main() {
  std::array<Node, 1> roots;
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  v1(roots);
}
