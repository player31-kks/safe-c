// expect: the result of 'refs[0]' points into 'refs', which a later call may move or free before the result of 'refs[0]' is used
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
int g(std::vector<SRef> &refs) {
  std::string_view sv = refs[0].get();
  refs[1].get() += "a long string that forces a reallocation";
  return use(sv);
}
int f(std::string &s) {
  std::vector<SRef> refs{SRef(s), SRef(s)};
  return g(refs);
}
