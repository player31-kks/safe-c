// expect: local variable 's' does not live long enough
#include <optional>
#include <string>
#include <string_view>
#include <vector>
using Row = std::vector<std::string_view>;
using Rows = std::vector<Row>;
static std::string make() { return std::string("a string long enough to be on the heap"); }
static size_t count(const Rows &v) {
  size_t n = 0;
  for (const Row &r : v)
    for (std::string_view x : r)
      for (char c : x)
        n += c == 'a';
  return n;
}
int main() {
  std::string_view q;
  {
    std::string s = make();
    Rows v;
    Row r;
    r.push_back(s);
    v.push_back(r);
    q = v[0][0];
  }
  return q[0];
}
