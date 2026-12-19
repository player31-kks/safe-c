// expect: '&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what '&' refers to [SCX0001]
// Ask 04 hostile: the comparator grows the field during the sort.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = std::vector<int>(40);
  std::vector<int>::iterator begin() { return v.begin(); }
  std::vector<int>::iterator end() { return v.end(); }
};
int main() {
  S s;
  std::ranges::sort(s, [&](int x, int y) {
    s.v.push_back(x);
    return x < y;
  });
  return s.v[0];
}
