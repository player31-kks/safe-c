// expect: reading a member before it is built is not allowed; until then it is uninitialized memory [SCX0156]
#include <string>
#include <vector>
struct D {
  std::string c;
  std::string s;
  D() : D(s, 0) {}
  D(const std::string &x, int) : c(x), s("hi") {}
  D(int n) : c("a"), s(n, 'b') {}
};
int main() {
  std::vector<D> v;
  v.reserve(1);
  v.emplace_back(5000);
  v.pop_back();
  v.emplace_back();
  return v[0].c.size() == 5000 ? 7 : 3;
}
