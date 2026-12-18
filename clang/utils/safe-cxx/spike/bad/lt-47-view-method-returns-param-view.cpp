// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// A view method returns what a view-class reference parameter borrows; callers think it carries only what the object borrows.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
class [[gsl::Pointer]] Lexer {
  std::string_view src_;
public:
  explicit Lexer(std::string_view s) : src_(s) {}
  std::string_view either(const Src &o) const {
    if (src_.empty())
      return o.get();
    return src_;
  }
};
int main() {
  std::string none;
  Lexer lx(none);
  std::string_view r = lx.either(Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
