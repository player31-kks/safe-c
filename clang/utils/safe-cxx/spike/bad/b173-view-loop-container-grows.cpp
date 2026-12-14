// expect: which a later call may move or free
// The body grows the container it loops over: the views taken on earlier
// passes point into elements the growth moves.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;
int main() {
  std::vector<std::vector<Node>> g(1, std::vector<Node>(1));
  g.reserve(1);
  Views views;
  for (auto &x : g) {
    views.push_back(std::span<Node>(x));
    if (g.size() < 2)
      g.push_back(std::vector<Node>(1));
  }
  printf("%d\n", views[0][0].value);
}
