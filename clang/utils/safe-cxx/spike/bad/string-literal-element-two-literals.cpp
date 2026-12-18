// Two literals for one std::string element are string(first, last) over two
// unrelated arrays (issue #144).
// expect: '"abc"' is forwarded to a constructor as a pointer, string literal or iterator; the checker cannot see what the new object keeps of it [SCX0032]
#include <string>
#include <vector>
void f() {
  std::vector<std::string> v;
  v.emplace_back("abc", "def");
}
