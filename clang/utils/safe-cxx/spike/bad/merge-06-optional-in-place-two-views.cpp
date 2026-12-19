// expect: 'b' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'b' refers to [SCX0001]
// Merge point: a constructor the library runs. optional's in_place
// constructor forwards both views to Two's constructor.
#include <cstdio>
#include <optional>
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
  std::span<Node> a(roots), b(roots[0].children);
  std::optional<Two> o(std::in_place, a, b);
  if (o)
    o->run();
}
