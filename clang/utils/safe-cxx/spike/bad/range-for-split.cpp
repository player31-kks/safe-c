// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// A range-for over a class whose begin and end return different members.
#include <deque>
#include <algorithm>
#include <ranges>
struct Two {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
  std::deque<int>::iterator begin() { return a.begin(); }
  std::deque<int>::iterator end() { return b.end(); }
};
int main() {
  Two t;
  for (int &x : t) x = 7;
  return 0;
}
