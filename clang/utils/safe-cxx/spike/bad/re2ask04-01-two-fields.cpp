// expect: a range whose begin() and end() may come from different containers
// Ask 04 hostile: begin() and end() forward to two different fields.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> a = std::vector<int>(2), b = std::vector<int>(64);
  std::vector<int>::iterator begin() { return a.begin(); }
  std::vector<int>::iterator end() { return b.end(); }
};
int main() {
  S s;
  std::ranges::sort(s);
  return s.a[0];
}
