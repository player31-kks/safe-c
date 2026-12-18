// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
#include <string>
#include <string_view>
#include <vector>
#define LONG "a string long enough to live on the heap, not inline"
#define LONGER LONG LONG LONG
#define VIEW                                                                   \
  std::string_view s_;                                                         \
                                                                               \
public:                                                                        \
  S(const std::string &s) : s_(s) {}                                           \
  char at0() const { return s_[0]; }
class [[gsl::Pointer]] Rf {
  const std::string &r_;

public:
  Rf(const std::string &s) : r_(s) {}
  const std::string &pickRef(const Rf &o) const { return o.r_; }
};
int main() {
  std::string keep = LONG;
  Rf a(keep);
  std::string_view r;
  {
    std::string t = LONG;
    Rf b(t);
    r = a.pickRef(b);
  }
  return r[0];
}
