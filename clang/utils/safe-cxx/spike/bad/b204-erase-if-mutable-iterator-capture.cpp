// expect: a mutable callable holding a view or iterator handed to a library function
#include <algorithm>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<Node> v(3);
  for (Node& n : v) n.kids.resize(4);
  v[1].x = 1; v[2].x = 1;
  int sum = 0;
  std::erase_if(v, [it = std::vector<Node>::const_iterator(), first = true, &sum](const Node& n) mutable {
    if (first) { it = n.kids.begin(); first = false; } else sum += (*it).x;
    return n.x == 0;
  });
  return sum;
}
