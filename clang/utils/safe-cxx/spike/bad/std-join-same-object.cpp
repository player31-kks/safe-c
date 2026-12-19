// expect: 'v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v' refers to [SCX0001]
// Two threads given the same vector would race on it.
#include <safe/join.hpp>
#include <vector>
int main() {
  std::vector<int> v = {1, 2};
  safe::join([](std::vector<int> &x) { x.push_back(1); }, v,
             [](std::vector<int> &x) { x.push_back(2); }, v);
}
