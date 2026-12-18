// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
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
  const std::size_t &posRef() const { return pos_; }
};
struct M {
  int k = 0;
  Pos mk(const Lexer &l [[clang::lifetimebound]]) const {
    return Pos(l.posRef());
  }
};
int main() {
  std::string s = "ab";
  M m;
  Pos p = m.mk(Lexer(s));
  return (int)p.get();
}
