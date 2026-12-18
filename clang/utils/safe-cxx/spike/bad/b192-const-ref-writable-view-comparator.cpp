// expect: std::nth_element may call the callable with the same element as both arguments, and the callable takes writable references; two writable views of one element are not allowed [SCX0031]
#include <algorithm>
#include <span>
#include <vector>
struct Node { std::vector<Node> children; int value{}; };
inline std::vector<Node> mk() {
  std::vector<Node> r(2);
  for (Node& n : r) { n.children.resize(2); for (Node& c : n.children) c.children.resize(2); }
  return r;
}
void test() {
  std::vector<std::vector<Node>> bases;
  for (int i = 0; i < 64; i++) bases.push_back(mk());
  std::vector<std::span<Node>> r;
  for (std::vector<Node>& b : bases) r.push_back(std::span<Node>(b));
  std::nth_element(r.begin(), r.begin() + 32, r.end(), [](const std::span<Node>& a, const std::span<Node>& b) {
    if (a[0].children.empty() || b[0].children.empty()) return false;
    const Node& k = b[0].children[0];
    a[0].children = std::vector<Node>(100);
    return k.value < 0;
  });
}
