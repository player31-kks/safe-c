// expect: this view class field points into the object itself; a view class is copied freely, and a copy would point into the old object [SCX0007]
// Self-referential view class: the token from a view method outlives the temporary lexer.
#include <cstddef>
#include <string>
#include <string_view>
class [[gsl::Pointer]] Pos {
  const std::size_t &n_;
public:
  explicit Pos(const std::size_t &n) : n_(n) {}
  std::size_t get() const { return n_; }
};
class [[gsl::Pointer]] Lexer {
  std::string_view src_;
  std::size_t pos_ = 0;
  const std::size_t &at_;
public:
  explicit Lexer(std::string_view s) : src_(s), at_(pos_) {}
  void step() { ++pos_; }
  Pos where() const { return Pos(at_); }
};
static Pos scan(const std::string &s) {
  Lexer lx(s);
  lx.step();
  return lx.where();
}
int main() {
  std::string s = "abc";
  Pos p = scan(s);
  return (int)p.get();
}
