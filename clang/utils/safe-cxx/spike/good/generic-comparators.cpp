// Comparators with deduced parameters are judged by the element type the
// algorithm hands them: on numbers, strings and owning values they compile.
#include <algorithm>
#include <atomic>
#include <string>
#include <vector>
struct Node { std::vector<Node> children; int value = 0; };
std::atomic<int> sorts{0};
std::atomic<bool> done{false};
int main() {
  std::vector<int> v{3, 1, 2};
  std::sort(v.begin(), v.end(), [](auto a, auto b) { return a < b; });
  std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) { return a < b; });
  std::vector<std::string> s{"b", "a"};
  std::sort(s.begin(), s.end(), [](const auto &a, const auto &b) { return a < b; });
  std::vector<Node> n(3);
  std::sort(n.begin(), n.end(), [](const auto &a, const auto &b) { return a.value < b.value; });
  sorts.fetch_add(4);
  done = true;
  return sorts.load() == 4 && done.load() ? 0 : 1;
}
