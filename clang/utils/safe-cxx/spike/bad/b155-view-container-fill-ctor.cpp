// expect: this fills a container of writable views other than one view at a time; one view could land in several elements [SCX0012]
// A vector holding one writable span twice, sorted by the library.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
#include <algorithm>
void visit(std::span<Node> s) {
  bool r = std::ranges::is_sorted(std::vector<std::span<Node>>(2, s), [](std::span<Node> a, std::span<Node> b) {
    Node &c = b[0].children[0];
    a[0].children.reserve(a[0].children.capacity() + 1);
    return c.value == 42;
  });
  printf("%d\n", r);
}
int main() {
  std::array<Node, 1> roots;
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  visit(roots);
}
