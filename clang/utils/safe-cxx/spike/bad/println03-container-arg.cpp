// expect: 'r' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'r' refers to [SCX0001]
// Only scalars, strings and views count as read-only format arguments; a
// vector and a reference into it still may not be passed together.
#include <print>
#include <vector>

int main() {
  std::vector<int> v{1, 2};
  int &r = v[0];
  std::println("{} {}", v, r);
}
