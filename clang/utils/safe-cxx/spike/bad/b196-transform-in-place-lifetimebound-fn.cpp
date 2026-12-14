// expect: a callable returning a reference or view handed to a library function
#include <algorithm>
#include <vector>
#include <array>
#include <deque>
struct Node { std::vector<Node> kids; int x = 0; };
const Node& child(const Node& n [[clang::lifetimebound]]) { return n.kids[0]; }
int main() {
  std::vector<Node> s(1);
  s[0].kids.resize(1);
  s[0].kids[0].kids.resize(4);
  std::transform(s.begin(), s.end(), s.begin(), child);
  return s[0].x;
}
