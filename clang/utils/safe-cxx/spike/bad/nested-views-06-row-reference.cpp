// expect: 'r' points into 'v'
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
  Rows v(1);
  const Row &r = v[0];
  v.push_back(Row());
  return (int)r.size();
}
