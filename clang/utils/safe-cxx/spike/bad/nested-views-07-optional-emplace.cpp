// expect: changing a container of views other than through its variable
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
  std::vector<std::optional<std::string_view>> v(1);
  {
    std::string s = make();
    v[0].emplace(s);
  }
  for (const auto &o : v)
    if (o)
      return (*o)[0];
  return (int)count({});
}
