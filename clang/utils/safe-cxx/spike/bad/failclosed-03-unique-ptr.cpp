// expect: 'ec' points into 'c', which a later call may move or free before 'ec' is used
// A function declared with no body that returns a std::error_code given a std::unique_ptr to a category:
// the code may point at a category the argument owns, so freeing that
// category leaves the code dangling. A type that can hold a category at any
// depth is borrowed.
#include <string>
#include <system_error>
#include <memory>
struct Cat : std::error_category {
  std::string tag = std::string("cat-category-name-long-enough-to-heap");
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return tag; }
};
std::error_code pick(std::unique_ptr<Cat> &c);
int main() {
  std::unique_ptr<Cat> c = std::make_unique<Cat>();
  std::error_code ec = pick(c);
  c.reset();
  return (int)ec.message().size();
}
