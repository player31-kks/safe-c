// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
// Narrowing: returns a or an iterator taken from a view-class reference parameter.
#include <string>
#include <string_view>
#include <vector>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
class [[gsl::Pointer]] Rows {
  std::vector<int>::const_iterator b_;
public:
  explicit Rows(std::vector<int>::const_iterator b) : b_(b) {}
  std::vector<int>::const_iterator first() const { return b_; }
};
std::vector<int>::const_iterator pick(const std::vector<int> &a, const Rows &r) {
  if (a.empty())
    return r.first();
  return a.begin();
}
int main() {
  std::vector<int> none;
  std::vector<int> v(64, 9);
  Rows rows(v.begin());
  auto it = pick(none, rows);
  v = std::vector<int>(4096, 1);
  return *it;
}
