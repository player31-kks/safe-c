// expect: Safe C++ cannot prove 'i < v.size()' for 'v[i]' [SCX0228]
// example: SCX0228
// A __bounds_proven function has no run-time check to fall back on.
#include <cstddef>
#include <vector>
[[clang::annotate("safec_bounds_proven")]] static int at(const std::vector<int>& v, std::size_t i) {
  return v[i];
}
int main() { return at(std::vector<int>(1, 7), 3); }
