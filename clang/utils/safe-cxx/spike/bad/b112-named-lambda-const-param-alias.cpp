// expect: 'vec[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'vec[0]' refers to [SCX0001]
#include <string>
#include <vector>
int g(std::vector<std::string> &v, const std::string &s) {
  auto f = [&] { return (int)s.size(); };
  v.clear();
  return f();
}
int main() {
  std::vector<std::string> vec{"abc"};
  return g(vec, vec[0]);
}
