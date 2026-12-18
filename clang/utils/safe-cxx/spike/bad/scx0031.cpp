// expect: std::equal may call 'cmp' with the same element as both arguments, and 'cmp' takes writable views; two writable views of one element are not allowed [SCX0031]
// example: SCX0031
#include <algorithm>
#include <span>
#include <vector>
bool cmp(std::span<int> a, std::span<int> b);
bool same(std::vector<std::span<int>> vs, std::vector<std::span<int>> ws) {
  return std::equal(vs.begin(), vs.end(), ws.begin(), ws.end(), cmp);
}
