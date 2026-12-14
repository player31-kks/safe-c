// expect: a mutable callable holding a view or iterator handed to a library function
#include <algorithm>
#include <span>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<Node> v(3);
  for (Node& n : v) n.kids.resize(4);
  int sum = 0;
  std::for_each(v.begin(), v.end(), [last = std::span<const Node>(), &sum](Node& n) mutable {
    if (!last.empty()) sum += last[0].x;
    last = n.kids;
    n.kids.clear();
    n.kids.shrink_to_fit();
  });
  return sum;
}
