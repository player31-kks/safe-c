// Only a literal is known to be NUL-terminated and static (issue #144).
// expect: 'p' is forwarded to a constructor as a pointer, string literal or iterator; the checker cannot see what the new object keeps of it [SCX0032]
#include <string>
#include <vector>
void f(const char *p) {
  std::vector<std::string> v;
  v.emplace_back(p);
}
