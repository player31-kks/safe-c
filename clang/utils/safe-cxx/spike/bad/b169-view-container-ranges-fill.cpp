// expect: this fills a container of writable views other than one view at a time; one view could land in several elements [SCX0012]
// std::ranges::fill puts one writable span into every element.
#include <algorithm>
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
int main() {
  std::vector<Node> roots(1), other(1);
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  Views views;
  views.push_back(std::span<Node>(roots));
  views.push_back(std::span<Node>(other));
  std::ranges::fill(views, std::span<Node>(roots));
  visit(views);
}
