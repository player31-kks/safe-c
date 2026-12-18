// expect: 'first' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <string>
#include <string_view>
#include <vector>
__unsafe const char &first(const std::string &s) { return s[0]; }
char f() {
  std::string s = "ab";
  const char &c = first(s);
  s.assign(100, 'y');
  return c;
}
