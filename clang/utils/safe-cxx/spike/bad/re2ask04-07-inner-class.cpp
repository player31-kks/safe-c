// expect: a range whose begin() and end() may come from different containers
// Ask 04 hostile: the field is a class of our own with a mismatched range.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct In {
  std::vector<int> a = std::vector<int>(2), b = std::vector<int>(64);
  std::vector<int>::iterator begin() { return a.begin(); }
  std::vector<int>::iterator end() { return b.end(); }
};
struct S {
  In in;
  std::vector<int>::iterator begin() { return in.begin(); }
  std::vector<int>::iterator end() { return in.end(); }
};
int main() {
  S s;
  std::ranges::sort(s);
  return s.in.a[0];
}
