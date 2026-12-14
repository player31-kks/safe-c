// expect: capturing a reference, view or iterator by reference
// The same with [&sp = std::as_const(sp)].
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
  const std::span<const Node> sp = v;
  std::for_each(v.begin(), v.end(), [&](Node &n) {
    for (int k : sp[0].kids)
      n.kids.push_back(k);
  });
  std::printf("%zu\n", v[0].kids.size());
}
