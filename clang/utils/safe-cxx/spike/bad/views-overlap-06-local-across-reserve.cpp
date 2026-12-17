// expect: points into 'roots', which a later call may move or free
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
void f() { std::array<Node,1> roots; std::vector<std::span<Node>> views; views.push_back(std::span<Node>(roots)); std::span<Node> second(roots[0].children); auto &c = views[0][0].children; c.reserve(c.capacity()+1); printf("%d\n", second[0].value); }
