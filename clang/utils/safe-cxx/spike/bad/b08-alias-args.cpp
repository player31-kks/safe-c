// expect: 'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v[0]' refers to [SCX0001]
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
void g(std::vector<int> &v, int &x) {
  v.push_back(1);
  x = 2;
}
void f() {
  std::vector<int> v{1};
  g(v, v[0]);
}
