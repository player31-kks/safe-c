// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// example: SCX0006
#include <string>
#include <string_view>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
std::string_view pick(const std::string &a, const Src &b) {
  if (a.empty())
    return b.get();
  return a;
}
