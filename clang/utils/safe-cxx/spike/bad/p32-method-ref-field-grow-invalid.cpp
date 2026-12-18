// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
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
struct Bag {
  std::vector<int> items;
  void grow() { items.push_back(1); }
  int f() {
    int &r = items[0];
    grow();
    return r;
  }
};
