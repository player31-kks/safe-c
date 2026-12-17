// expect: reading a view class's borrow from outside
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
struct Two { std::span<Node> a; std::span<Node> b; };
void visit(Two t) { auto &c = t.a[0].children; c.reserve(c.capacity()+1); printf("%d\n", t.b[0].value); }
void f() { std::array<Node,1> roots; Two t{std::span<Node>(roots), std::span<Node>(roots[0].children)}; visit(t); }
