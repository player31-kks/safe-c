// expect: 'boxes' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'boxes' refers to [SCX0001]
// A template swap may be instantiated for two places of one type.
#include <algorithm>
#include <vector>
template <class T> struct Box {
  std::vector<T> v;
};
template <class T> void swap(Box<T>& a, Box<T>& b) {
  for (const T& x : a.v)
    b.v.push_back(x);
}
int main() {
  std::vector<Box<int>> boxes(1, Box<int>{{1, 2, 3}});
  std::ranges::swap_ranges(boxes, boxes);
  return (int)boxes[0].v.size();
}
