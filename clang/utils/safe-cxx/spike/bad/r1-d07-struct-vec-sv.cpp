// expect: field 'vs' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
#include <string>
#include <string_view>
#include <vector>
struct S {
  std::vector<std::string_view> vs;
};
S mk(const std::string &s) {
  S r;
  r.vs.push_back(s);
  return r;
}
int main() {
  S x;
  {
    std::string s(100, 'a');
    x = mk(s);
  }
  return x.vs[0][5];
}
