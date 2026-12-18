// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Elision picks the parameter of the result's own type (a); the body returns what view-class reference b borrows.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
std::string_view pick(std::string_view a, const Src &b) { return b.get(); }
int main() {
  std::string keep = "k";
  std::string_view r = pick(keep, Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
