// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// One writable span twice in a braced array, sorted by the library: the
// comparator grows a vector through one and reads through the other.
#include <algorithm>
#include <array>
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
int main() {
  std::vector<Node> roots(1);
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  std::span<Node> s(roots);
  bool r = std::ranges::is_sorted(
      std::array<std::span<Node>, 2>{s, s},
      [](std::span<Node> a, std::span<Node> b) {
        Node &c = b[0].children[0];
        a[0].children.clear();
        a[0].children.shrink_to_fit();
        return c.value == 42;
      });
  printf("%d\n", r);
}
