// expect: 'e' points into 'vv', which a later call may move or free before 'e' is used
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
int f(std::vector<std::vector<int>> &vv, int i, int j) {
  std::vector<int> &a = vv[i];
  std::vector<int> &b = vv[j];
  int &e = a[0];
  b.push_back(1);
  return e;
}
