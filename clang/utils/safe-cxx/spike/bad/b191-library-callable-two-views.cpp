// expect: a function taking writable references handed to a library function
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

bool compare(View a, View b) {
  a[0] = std::move(b[0].children[0]);
  return a[0].value == 42;
}

int main() {
  Node root[] = {{std::vector<Node>(100'000)}};
  std::array<View, 1> v{root};
  return std::equal(v.begin(), v.end(), v.begin(), v.end(), compare);
}
