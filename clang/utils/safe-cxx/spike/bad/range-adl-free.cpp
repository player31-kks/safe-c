// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// Free begin and end found by argument-dependent lookup return different members.
#include <deque>
#include <algorithm>
#include <ranges>
namespace mine {
struct Two {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
};
std::deque<int>::iterator begin(Two &t) { return t.a.begin(); }
std::deque<int>::iterator end(Two &t) { return t.b.end(); }
} // namespace mine
int main() {
  mine::Two t;
  std::ranges::fill(t, 7);
  return 0;
}
