// expect: this view class field points into the object itself; a view class is copied freely, and a copy would point into the old object [SCX0007]
// A view class whose reference field points at its own scalar field, returned by copy from a factory.
#include <cstddef>
#include <string>
#include <string_view>
class [[gsl::Pointer]] Lexer {
  std::string_view src_;
  std::size_t pos_ = 7;
  const std::size_t &self_;
public:
  explicit Lexer(std::string_view s) : src_(s), self_(pos_) {}
  std::size_t cur() const { return self_; }
};
static Lexer make(std::string_view s) {
  Lexer l(s);
  return Lexer(l);
}
static int use(const std::string &s) {
  Lexer a = make(s);
  return (int)a.cur();
}
int main() {
  std::string s = "ab";
  return use(s);
}
