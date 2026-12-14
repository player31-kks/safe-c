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
  std::priority_queue<Node, std::vector<Node>, Cmp> s;
  Node n;
  n.kids.resize(2);
  s.push(n);
  return static_cast<int>(s.size());
}
