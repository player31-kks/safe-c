// expect: this re-points the caller's view, reference or iterator at a borrow of something the signature does not name; callers would not keep it alive [SCX0013]
#include <string>
#include <string_view>
void f(std::string_view &out, const std::string &s) { out = s; }
int main() {
  std::string_view sv;
  std::string a(100, 'x');
  f(sv, a);
  a = "y";
  a.shrink_to_fit();
  return sv[0];
}
