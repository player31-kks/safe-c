// expect: 'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::span<Node>(roots[0].children)' refers to [SCX0001]
// Merge point: a call. The object already holds a view of roots; the argument
// views roots[0].children.
#include <cstdio>
#include <span>
#include <vector>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

class One {
  std::span<Node> a;

public:
  explicit One(std::span<Node> x) : a(x) {}
  void use(std::span<Node> b) const {
    a[0].children.reserve(65536);
    printf("%d\n", b[0].value);
  }
};

int main() {
  std::vector<Node> roots(1);
  roots[0].children.resize(1);
  One o{std::span<Node>(roots)};
  o.use(std::span<Node>(roots[0].children));
}
