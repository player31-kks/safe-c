// run:
// A view copied out through -> or a row iterator may be used while the string lives.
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
  std::string s = make();
  std::string_view a, b, c, d;
  {
    Row v;
    v.push_back(s);
    a = v.begin()->substr(0);
    std::optional<std::string_view> o;
    o = s;
    b = o->substr(0);
    std::vector<Row> rows;
    rows.push_back(v);
    c = rows.cbegin()->front();
    std::span<const Row> p(rows);
    d = p[0][0];
  }
  return a == s && b == s && c == s && d == s && count(a) > 0 ? 0 : 1;
}
