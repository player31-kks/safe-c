// expect: capturing a reference, view or iterator by reference
// A view captured by reference: the analysis sees only the closure's borrow, so
// the overlap with the algorithm's range is missed.
#include <algorithm>
#include <cstdio>
#include <span>
#include <utility>
#include <vector>
struct Node {
  std::vector<int> kids;
};
int main() {
  std::vector<Node> v(1);
  v[0].kids = {1, 2};
  v[0].kids.shrink_to_fit();
  std::span<const Node> sp = v;
  std::for_each(v.begin(), v.end(), [&sp = std::as_const(sp)](Node &n) {
    for (int k : sp[0].kids)
      n.kids.push_back(k);
  });
  std::printf("%zu\n", v[0].kids.size());
}
