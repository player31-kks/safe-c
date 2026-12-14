// expect: an argument that overlaps a mutable reference argument
// A part of an element, not an element itself: the standard's guarantee for
// push_back covers an element of the container, not memory inside one.
#include <cstdio>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
int main() {
  std::vector<Node> v(1);
  v[0].children.resize(1);
  v.push_back(v[0].children[0]);
  printf("%d\n", (int)v.size());
}
