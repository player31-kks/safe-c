// expect: a mutable callable holding a view or iterator handed to a library function
#include <algorithm>
#include <span>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<Node> v(3);
  for (Node& n : v) n.kids.resize(4);
  v[1].x = 1; v[2].x = 1;
  int sum = 0;
  std::erase_if(v, [last = std::span<const Node>(), &sum](const Node& n) mutable {
    if (last.empty()) last = n.kids; else sum += last[0].x;
    return n.x == 0;
  });
  return sum;
}
