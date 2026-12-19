// expect: 'a.total' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'a.total' refers to [SCX0001]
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
struct Acc {
  int total = 0;
  void add(const int &d) { total += d; }
};
int f() {
  Acc a;
  a.add(a.total);
  return a.total;
}
