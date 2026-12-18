// example: SCX0031
#include <algorithm>
#include <span>
#include <vector>
bool cmp(std::span<const int> a, std::span<const int> b) { return a.size() == b.size(); }
bool same(std::vector<std::span<const int>> vs, std::vector<std::span<const int>> ws) {
  return std::equal(vs.begin(), vs.end(), ws.begin(), ws.end(), cmp);
}
