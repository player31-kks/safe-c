// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Narrowing: b copied into a local view object first, then its method called.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
std::string_view pick(const std::string &a, const Src &b) {
  Src c = b;
  if (a.empty())
    return c.get();
  return a;
}
int main() {
  std::string none;
  std::string_view r = pick(none, Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
