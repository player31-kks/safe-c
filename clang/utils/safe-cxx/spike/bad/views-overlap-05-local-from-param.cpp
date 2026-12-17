// expect: points into 'a', which a later call may move or free
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
void visit(std::span<Node> a) { std::span<Node> s2(a[0].children); auto &c = a[0].children; c.reserve(c.capacity()+1); printf("%d\n", s2[0].value); }
