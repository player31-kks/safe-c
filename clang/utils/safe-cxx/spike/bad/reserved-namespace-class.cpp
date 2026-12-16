// expect: a declaration in a reserved-name namespace
// A class of our own in namespace __mine, which was trusted as the library.
#include <vector>
#include <span>
struct Node { std::vector<Node> children; int v = 0; };
namespace __mine {
struct Grower {
  void grow(std::span<Node> s) const { s[0].children.reserve(1000); }
};
}
int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  std::span<Node> s(roots);
  const Node &y = s[0].children[0];
  __mine::Grower g;
  g.grow(s);
  return y.v;
}
