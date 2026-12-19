// expect: 'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::span<Node>(roots[0].children)' refers to [SCX0001]
// A reserve() through one span frees the buffer a second, overlapping span reads.
#include <vector>
#include <span>
#include <array>
#include <cstdio>
struct Node { std::vector<Node> children; int value = 42; };
class Two {
  std::span<Node> a_, b_;
public:
  Two(std::span<Node> a, std::span<Node> b) : a_(a), b_(b) {}
  std::span<Node> a() const { return a_; }
  std::span<Node> b() const { return b_; }
};
void visit(Two t) { auto &c = t.a()[0].children; c.reserve(c.capacity()+1); printf("%d\n", t.b()[0].value); }
void f() { std::array<Node,1> roots; Two t(std::span<Node>(roots), std::span<Node>(roots[0].children)); visit(t); }
