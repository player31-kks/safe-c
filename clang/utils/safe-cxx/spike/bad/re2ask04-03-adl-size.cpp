// expect: a range whose begin() and end() may come from different containers
// Ask 04 hostile: a free size() found by ADL instead of a member.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = std::vector<int>(2);
  std::vector<int>::iterator begin() { return v.begin(); }
  std::vector<int>::iterator end() { return v.end(); }
};
std::size_t size(S &) { return 64; }
int main() {
  S s;
  std::ranges::sort(s);
  std::span<int> sp(s);
  return sp[40];
}
