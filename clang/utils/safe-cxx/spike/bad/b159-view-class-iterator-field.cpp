// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// The same with a vector<Node>::iterator field.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node {
  std::vector<Node> children;
  int value = 42;
};

struct [[gsl::Pointer]] NodeIt {
  std::vector<Node>::iterator it;
  NodeIt(std::vector<Node>::iterator it) : it(it) {}
  Node &get() const { return *it; }
  NodeIt kid() const { return NodeIt(it->children.begin()); }
};
using Its = std::vector<NodeIt>;
void visit(Its its) {
  auto &children = its[0].get().children;
  children.reserve(children.capacity() + 1);
  printf("%d\n", its[1].get().value);
}
int main() {
  std::vector<Node> roots(1);
  roots[0].children.reserve(65536);
  roots[0].children.resize(1);
  NodeIt a(roots.begin());
  Its its;
  its.push_back(a);
  its.push_back(a.kid());
  visit(its);
}
