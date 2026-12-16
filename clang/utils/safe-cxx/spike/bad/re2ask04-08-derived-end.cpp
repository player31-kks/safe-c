// expect: a range whose begin() and end() may come from different containers
// Ask 04 hostile: a derived class hides end() with another field.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = std::vector<int>(2);
  std::vector<int>::iterator begin() { return v.begin(); }
  std::vector<int>::iterator end() { return v.end(); }
};
struct D : S {
  std::vector<int> w = std::vector<int>(64);
  std::vector<int>::iterator end() { return w.end(); }
};
int main() {
  D d;
  std::ranges::sort(d);
  return d.v[0];
}
