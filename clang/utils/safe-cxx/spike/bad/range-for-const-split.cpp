// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// The const form of range-for-split.
#include <deque>
#include <algorithm>
#include <ranges>
struct Two {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
  std::deque<int>::const_iterator begin() const { return a.cbegin(); }
  std::deque<int>::const_iterator end() const { return b.cend(); }
};
int main() {
  const Two t;
  int n = 0;
  for (int x : t) n += x;
  return n;
}
