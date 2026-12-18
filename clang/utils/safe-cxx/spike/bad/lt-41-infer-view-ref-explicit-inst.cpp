// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Function template explicitly instantiated before use, so its narrowed contract is in place for main.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
template <class S> std::string_view pick(const std::string &a, const S &b) {
  if (a.empty())
    return b.get();
  return a;
}
template std::string_view pick<Src>(const std::string &, const Src &);
int main() {
  std::string none;
  std::string_view r = pick(none, Src(std::string(64, 'q')));
  return (int)(unsigned char)r[0];
}
