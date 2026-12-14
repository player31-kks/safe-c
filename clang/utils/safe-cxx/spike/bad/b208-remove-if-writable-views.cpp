// expect: removing elements from a container of views that can write memory-owning elements
// remove_if copies each kept view over an earlier one and leaves the old copy:
// two writable views of one Node in one container.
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
  (void)std::remove_if(r.begin(), r.end(), [](std::span<Node> a) -> bool { a[0].kids.clear(); a[0].kids.shrink_to_fit(); return a[0].x == 0; });
  (void)sum;
}
