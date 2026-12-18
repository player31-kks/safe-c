// expect: this view class field points into the object itself; a view class is copied freely, and a copy would point into the old object [SCX0007]
// A view class whose reference field points at its own scalar field: a view method hands it out as if it were borrowed.
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <array>
#include <span>
#include <memory>
#include <functional>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
class [[gsl::Pointer]] Pos {
  const std::size_t &n_;
public:
  explicit Pos(const std::size_t &n) : n_(n) {}
  std::size_t get() const { return n_; }
};
class [[gsl::Pointer]] Lexer {
  std::string_view src_;
  std::size_t pos_ = 7;
  const std::size_t &self_;
public:
  explicit Lexer(std::string_view s) : src_(s), self_(pos_) {}
  Pos pos() const { return Pos(self_); }
};
int main() {
  std::string s = "ab";
  Pos p = Lexer(s).pos();
  return (int)p.get();
}
