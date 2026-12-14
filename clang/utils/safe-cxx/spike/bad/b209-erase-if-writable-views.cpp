// expect: removing elements from a container of views that can write memory-owning elements
#include <algorithm>
#include <iterator>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
inline Node mkn() { Node n; n.kids.resize(1); n.kids[0].kids.resize(4); return n; }
void test() {
  std::vector<std::vector<Node>> bases(64); for (size_t i = 0; i < bases.size(); i++) { bases[i].push_back(mkn()); bases[i][0].x = int(i); } std::vector<std::span<Node>> r; for (std::vector<Node>& b : bases) r.push_back(std::span<Node>(b));
  int sum = 0;
  std::erase_if(r, [st = std::span<const Node>(), &sum](std::span<Node> a) mutable -> bool { if (st.empty()) st = std::span<const Node>(a[0].kids); else sum += st[0].x; a[0].kids.clear(); a[0].kids.shrink_to_fit(); return a[0].x == 0; });
  (void)sum;
}
