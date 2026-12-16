// Counterpart of bad/range-*.cpp: a class forwarding begin() and end() to one
// member, and a class derived from std::deque that redeclares no range
// member, in a range-for loop and given to a std::ranges algorithm.
#include <algorithm>
#include <deque>
#include <ranges>
struct One {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int>::iterator begin() { return a.begin(); }
  std::deque<int>::iterator end() { return a.end(); }
};
struct Derived : std::deque<int> {
  Derived() : std::deque<int>(4, 1) {}
};
int main() {
  One t;
  for (int &x : t)
    x = 7;
  std::ranges::fill(t, 8);
  Derived d;
  for (int &x : d)
    x = 7;
  std::ranges::fill(d, 8);
  std::deque<int> q(4, 1);
  for (int &x : q)
    x = 7;
  std::ranges::fill(q, 8);
  return t.a[0] + d[0] + q[0] == 24 ? 0 : 1;
}
