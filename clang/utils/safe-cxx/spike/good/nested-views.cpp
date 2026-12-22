// run:
// A container of containers of read-only views borrows what any view in it borrows (safe-c-lean/SafeCxx/Nested.lean).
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
static Rows split(const std::vector<std::string> &lines [[clang::lifetimebound]]) {
  Rows out;
  for (const std::string &l : lines) {
    Row r;
    r.push_back(l);
    out.push_back(std::move(r));
  }
  return out;
}
int main() {
  std::vector<std::string> lines;
  lines.push_back(make());
  lines.push_back(make());
  Rows v = split(lines);
  size_t n = 0;
  for (size_t i = 0; i < v.size(); ++i)
    for (size_t j = 0; j < v[i].size(); ++j)
      n += v[i][j].size();
  std::vector<std::optional<std::string_view>> o;
  o.push_back(std::optional<std::string_view>(lines[0]));
  size_t m = o[0] ? o[0]->size() : 0;
  return n == 2 * lines[0].size() && m == lines[0].size() && v.back().back() == lines[1] && count(v) > 0 ? 0 : 1;
}
