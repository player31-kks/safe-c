// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// Ask 04 hostile: begin() returns end and end() returns begin.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = std::vector<int>(4);
  std::vector<int>::iterator begin() { return v.end(); }
  std::vector<int>::iterator end() { return v.begin(); }
};
int main() {
  S s;
  std::ranges::sort(s);
  return s.v[0];
}
