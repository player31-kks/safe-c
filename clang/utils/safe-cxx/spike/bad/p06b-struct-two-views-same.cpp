// expect: reading a view class's borrow from outside is not allowed; the checker ties a view class's borrows to callers only through its methods [SCX0095]
// Rust parity: both Safe C++ and Rust refuse this program.
#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
struct [[gsl::Pointer]] Ref {
  explicit Ref(int &r [[clang::lifetimebound]]) : r_(r) {}
  int &get() const { return r_; }
private:
  int &r_;
};
struct [[gsl::Pointer]] SRef {
  explicit SRef(std::string &r [[clang::lifetimebound]]) : r_(r) {}
  std::string &get() const { return r_; }
private:
  std::string &r_;
};
int use(std::string_view s) { return (int)s.size(); }
struct [[gsl::Pointer]] Pair { int &a; int &b; };
void bump(Pair p) { p.a += 1; p.b += p.a; }
int f() {
  int x = 1;
  bump(Pair{x, x});
  return x;
}
