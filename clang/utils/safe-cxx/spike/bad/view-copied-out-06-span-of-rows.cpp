// expect: local variable 's' does not live long enough
// The container outlives the string; the view copied out of it must not.
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
using Row = std::vector<std::string_view>;
static std::string make() { return std::string("a string long enough to be on the heap"); }
static size_t count(std::string_view x) {
  size_t n = 0;
  for (char c : x)
    n += c == 'a';
  return n;
}
int main() {
  std::string_view q;
  std::vector<Row> v;
  {
    std::string s = make();
    Row r;
    r.push_back(s);
    v.push_back(r);
    std::span<const Row> p(v);
    q = p[0][0];
  }
  return (int)count(q);
}
