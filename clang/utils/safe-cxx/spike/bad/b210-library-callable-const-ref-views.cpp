// expect: std::equal may call 'compare' with the same element as both arguments, and 'compare' takes writable references; two writable views of one element are not allowed [SCX0031]
// A const reference to a span of mutable elements still hands out writable elements: const View& is no fix.

#include <algorithm>
#include <array>
#include <span>
#include <utility>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};
using View = std::span<Node>;

bool compare(const View& a, const View& b) {
  // The generated move assignment replaces children first, destroying the
  // source node. It then reads value from that destroyed node.
  a[0] = std::move(b[0].children[0]);
  return a[0].value == 42;
}

int main() {
  Node root[] = {{std::vector<Node>(100'000)}};
  std::array<View, 1> v{root};
  
  // There is only one stored view. Both ranges visit it.
  return std::equal(v.begin(), v.end(), v.begin(), v.end(), compare);
}

