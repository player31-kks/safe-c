// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Narrowed contract drops b; the string b borrows is then reallocated.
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
  if (a.empty())
    return b.get();
  return a;
}
int main() {
  std::string none;
  std::string s(64, 'q');
  Src src(s);
  std::string_view r = pick(none, src);
  s = std::string(4096, 'z');
  return (int)(unsigned char)r[0];
}
