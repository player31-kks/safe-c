// expect: an initializer list of references, views or iterators
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
void visit(std::vector<std::span<Node>> views);
void f() { std::array<Node,1> roots; std::vector<std::span<Node>> views{std::span<Node>(roots), std::span<Node>(roots[0].children)}; visit(views); }
