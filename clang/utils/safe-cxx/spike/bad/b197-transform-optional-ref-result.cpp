// expect: a callable returning a reference or view handed to a library function
#include <algorithm>
#include <vector>
#include <optional>
struct Node { std::vector<Node> kids; int x = 0; };
int main() {
  std::vector<std::optional<Node>> s(1);
  s[0].emplace();
  s[0]->kids.resize(1);
  s[0]->kids[0].kids.resize(4);
  std::transform(s.begin(), s.end(), s.begin(),
                 [](const std::optional<Node>& n) -> const Node& { return n.value().kids[0]; });
  return 0;
}
