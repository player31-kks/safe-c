// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// A view method returns only what a view-class reference parameter borrows.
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
  std::string_view other(const Src &o) const { return o.get(); }
};
int main() {
  std::string keep = "k";
  Lexer lx(keep);
  std::string_view r = lx.other(Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
