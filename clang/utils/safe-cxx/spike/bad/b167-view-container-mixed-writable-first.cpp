// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A view class with a writable and a read-only span. The read-only span of
// the second element points into what the first element can grow: the check
// on entry compares a read-only part with a writable one too.
#include <cstdio>
#include <span>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
struct [[gsl::Pointer]] Mixed {
  std::span<Node> w;
  std::span<const Node> r;
  Mixed(std::span<Node> w, std::span<const Node> r) : w(w), r(r) {}
};
void visit(std::vector<Mixed> v) {
  v[0].w[0].children.reserve(v[0].w[0].children.capacity() + 1);
  printf("%d\n", v[1].r[0].value);
}
int main() {
  std::vector<Node> roots(1), other(1);
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  std::vector<Mixed> v;
  v.push_back(Mixed(std::span<Node>(roots), std::span<const Node>()));
  v.push_back(Mixed(std::span<Node>(other), std::span<const Node>(roots[0].children)));
  visit(v);
}
