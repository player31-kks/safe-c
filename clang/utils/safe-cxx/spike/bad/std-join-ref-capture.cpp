// expect: '[&](std::vector<int> &) { n++; }' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// The lambda captures n by reference and both threads write it.
#include <safe/join.hpp>
#include <vector>
int main() {
  int n = 0;
  std::vector<int> a, b;
  safe::join([&](std::vector<int> &) { n++; }, a, [&](std::vector<int> &) { n++; }, b);
  return n;
}
