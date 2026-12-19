// expect: 'v[0].children' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v[0].children' refers to [SCX0001]
// std::swap of a vector and a vector inside one of its elements: the first
// move empties v, so the second argument names memory the temporary now owns,
// and the last move assigns that temporary into a part of itself.
#include <cstdio>
#include <utility>
#include <vector>
struct Node {
  std::vector<Node> children;
  int value = 42;
};
int main() {
  std::vector<Node> v(1);
  v[0].children.resize(1);
  std::swap(v, v[0].children);
  printf("%d\n", (int)v.size());
}
