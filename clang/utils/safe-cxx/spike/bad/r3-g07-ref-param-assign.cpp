// expect: this re-points the caller's view, reference or iterator at a borrow of something the signature does not name; callers would not keep it alive [SCX0013]
#include <string>
#include <string_view>
void set(std::string_view &out, std::string_view in) { out = in; }
int main() {
  std::string_view sv = "l";
  {
    std::string a(100, 'x');
    set(sv, a);
  }
  return sv[0];
}
