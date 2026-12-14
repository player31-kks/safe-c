// expect: a callable returning a reference or view handed to a library function
#include <numeric>
#include <vector>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<int> s(1);
  Node init;
  init.kids.resize(1);
  init.kids[0].kids.resize(4);
  Node r = std::accumulate(s.begin(), s.end(), init,
                 [](const Node& acc, int) -> const Node& { return acc.kids[0]; });
  return r.x;
}
