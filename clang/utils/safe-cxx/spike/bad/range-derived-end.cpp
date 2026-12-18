// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// A class derived from std::deque hides end() with another member's.
#include <deque>
#include <algorithm>
#include <ranges>
struct Two : std::deque<int> {
  std::deque<int> b = std::deque<int>(4, 2);
  Two() : std::deque<int>(4, 1) {}
  std::deque<int>::iterator end() { return b.end(); }
};
int main() {
  Two t;
  std::ranges::fill(t, 7);
  return 0;
}
