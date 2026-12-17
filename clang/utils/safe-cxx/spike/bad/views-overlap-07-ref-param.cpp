// expect: a parameter that is a non-const reference to a reference, pointer, view or iterator
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
void visit(std::vector<std::span<Node>> &views) { auto &c = views[0][0].children; c.reserve(c.capacity()+1); printf("%d\n", views[1][0].value); }
void f(std::vector<std::span<Node>> &views, std::array<Node,1> &roots) { views.push_back(std::span<Node>(roots)); views.emplace_back(roots[0].children); visit(views); }
