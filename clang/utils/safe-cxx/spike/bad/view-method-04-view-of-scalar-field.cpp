// expect: this view class method returns a view of the object itself by value; the object can die before the view does [SCX0005]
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
  std::size_t pos_{};
public:
  explicit Lexer(std::string_view s) : src_(s) {}
  // Pos points into the lexer itself, not into what it borrows.
  Pos pos() const { return Pos(pos_); }
};
int main() {
  std::string s = "ab";
  Pos p = Lexer(s).pos();
  return (int)p.get();
}
