// expect: 'std::move(v[0])' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'std::move(v[0])' refers to [SCX0001]
// An element moved into its own container: the library may assume an rvalue
// argument aliases nothing ([res.on.arguments]).
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
int main() {
  std::vector<std::string> v{"a"};
  v.push_back(std::move(v[0]));
  printf("%d\n", (int)v.size());
}
