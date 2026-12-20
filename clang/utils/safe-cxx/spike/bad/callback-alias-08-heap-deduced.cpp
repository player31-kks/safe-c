// expect: names a comparator whose parameters are writable
// make_unique of a set and a deduced priority_queue, both with a writing comparator (core rule 6).
#include <memory>
#include <queue>
#include <set>
#include <vector>
struct Node { std::vector<Node> kids; int value = 0; };
struct Cmp {
  bool operator()(Node &a, Node &b) const { a.kids.clear(); return b.value < 0; }
};
int main() {
  std::vector<Node> v(2);
  auto p = std::make_unique<std::set<Node, Cmp>>();
  std::priority_queue q(Cmp{}, v);
  return 0;
}
