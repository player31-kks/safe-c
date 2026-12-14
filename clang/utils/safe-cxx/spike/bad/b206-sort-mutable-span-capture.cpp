// expect: a mutable callable holding a view or iterator handed to a library function
#include <algorithm>
#include <span>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<Node> v(8);
  for (Node& n : v) n.kids.resize(4);
  for (int i = 0; i < 8; ++i) v[i].x = 8 - i;
  int sum = 0;
  std::sort(v.begin(), v.end(), [last = std::span<const Node>(), &sum](const Node& a, const Node& b) mutable {
    if (!last.empty()) sum += last[0].x;
    last = a.kids;
    return a.x < b.x;
  });
  return sum;
}
