// expect: names a comparator whose parameters are writable
// A temporary priority_queue with a comparator that writes: no variable names the type (core rule 6).
// expect: points into 'b', which a later call may move or free
#include <queue>
#include <vector>
// The heap may compare an element with itself: the comparator's two
// parameters are one object, so clearing a frees what k points into.
struct Node { std::vector<Node> kids; int value = 0; };
struct Cmp {
  bool operator()(Node &a, Node &b) const {
    if (b.kids.empty()) return a.value < b.value;
    const Node &k = b.kids[0];
    a.kids.clear();
    return k.value < 0;
  }
};
int main() {

  Node n;
  n.kids.resize(2);
  using Q = std::priority_queue<Node, std::vector<Node>, Cmp>;
  Q().push(n);
  return 0;
}
