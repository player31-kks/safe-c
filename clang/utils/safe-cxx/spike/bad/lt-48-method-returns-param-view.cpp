// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Plain class method returns what a view-class reference parameter borrows (elided from this only).
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
struct Box {
  std::string own = "box";
  std::string_view either(const Src &o) const {
    if (own.empty())
      return o.get();
    return own;
  }
};
int main() {
  Box b;
  b.own.clear();
  std::string_view r = b.either(Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
