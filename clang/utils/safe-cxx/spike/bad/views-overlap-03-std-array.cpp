// expect: this view overlaps one already in the container; a function given the container could write through one while it reads the other [SCX0011]
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
void visit(std::array<std::span<Node>,2> views);
void f() { std::array<Node,1> roots; std::array<std::span<Node>,2> views{std::span<Node>(roots), std::span<Node>(roots[0].children)}; visit(views); }
