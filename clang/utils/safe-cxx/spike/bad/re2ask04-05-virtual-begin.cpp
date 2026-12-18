// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// Ask 04 hostile: a virtual begin() overridden to another field.
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>
struct S {
  std::vector<int> v = std::vector<int>(64);
  virtual std::vector<int>::iterator begin() { return v.begin(); }
  std::vector<int>::iterator end() { return v.end(); }
  virtual ~S() {}
};
struct D : S {
  std::vector<int> w = std::vector<int>(2);
  std::vector<int>::iterator begin() override { return w.begin(); }
};
int main() {
  D d;
  S &s = d;
  std::ranges::sort(s);
  return d.w[0];
}
