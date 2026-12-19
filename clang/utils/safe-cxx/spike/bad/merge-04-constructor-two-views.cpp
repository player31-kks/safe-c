// expect: 'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::span<Node>(roots[0].children)' refers to [SCX0001]
// Merge point: a constructor. A view class keeps two views its methods take to
// be apart.
#include <cstdio>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

class Two {
  std::span<Node> x, y;

public:
  Two(std::span<Node> p, std::span<Node> q) : x(p), y(q) {}
  void run() const {
    x[0].children.reserve(65536);
    printf("%d\n", y[0].value);
  }
};

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  Two t(std::span<Node>(roots), std::span<Node>(roots[0].children));
  t.run();
}
