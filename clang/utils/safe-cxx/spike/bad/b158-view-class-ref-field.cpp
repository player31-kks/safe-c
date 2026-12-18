// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A container of a checked view class whose field is a Node reference: a child view made by the view's own method overlaps it.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node {
  std::vector<Node> children;
  int value = 42;
};

struct [[gsl::Pointer]] NodeRef {
  Node &n;
  NodeRef(Node &n) : n(n) {}
  Node &get() const { return n; }
  NodeRef kid() const { return NodeRef(n.children[0]); }
};
using Refs = std::vector<NodeRef>;
void visit(Refs refs) {
  auto &children = refs[0].get().children;
  children.reserve(children.capacity() + 1);
  printf("%d\n", refs[1].get().value);
}
int main() {
  Node root;
  root.children.reserve(65536);
  root.children.resize(1);
  NodeRef a(root);
  Refs refs;
  refs.push_back(a);
  refs.push_back(a.kid());
  visit(refs);
}
