// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Static member: narrowed contract drops view-class parameter b.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
struct P {
  static std::string_view pick(const std::string &a, const Src &b) {
    if (a.empty())
      return b.get();
    return a;
  }
};
int main() {
  std::string none;
  std::string_view r = P::pick(none, Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
