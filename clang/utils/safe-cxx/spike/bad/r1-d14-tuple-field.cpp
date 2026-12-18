// expect: field 't' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
#include <tuple>
#include <vector>
struct S {
  std::tuple<int &> t;
};
S mk(std::vector<int> &v) { return S{std::tie(v[0])}; }
int main() {
  std::vector<int> v{1};
  S s = mk(v);
  v.resize(1000);
  return std::get<0>(s.t);
}
