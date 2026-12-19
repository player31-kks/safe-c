// expect: 's.v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 's.v[0]' refers to [SCX0001]
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct S {
  std::vector<int> v{1};
  void add(const int &x) {
    v.push_back(x);
    v.push_back(x);
  }
};
void f() {
  S s;
  s.add(s.v[0]);
}
