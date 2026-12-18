// expect: 'ec' points into 'v', which a later call may move or free before 'ec' is used
// A function declared with no body that returns a std::error_code given a std::variant holding a category:
// the code may point at a category the argument owns, so freeing that
// category leaves the code dangling. A type that can hold a category at any
// depth is borrowed.
#include <string>
#include <system_error>
#include <variant>
struct Cat : std::error_category {
  std::string tag = std::string("cat-category-name-long-enough-to-heap");
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return tag; }
};
std::error_code pick(std::variant<int, Cat> &v);
int main() {
  std::variant<int, Cat> v(std::in_place_index<1>);
  std::error_code ec = pick(v);
  v = 1;
  return (int)ec.message().size();
}
