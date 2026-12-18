// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A loop over a container of views: its elements are not places of their
// own (views of views may share memory), and the checker holds all their
// borrows as one, so a pass's view is not apart from an earlier pass's.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;
void visit(Views views) { printf("%d\n", views[1][0].value); }
int main() {
  std::vector<Node> a(1), b(1);
  Views c;
  c.push_back(std::span<Node>(a));
  c.push_back(std::span<Node>(b));
  Views views;
  for (const auto &v : c)
    views.push_back(v);
  visit(views);
}
