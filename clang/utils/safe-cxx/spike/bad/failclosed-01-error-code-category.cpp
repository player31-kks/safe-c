// expect: stack memory associated with local variable 'cat' is returned
// A std::error_code points at its category. Its name matches no borrow
// pattern, so the checker took it as owning plain data and let one outlive the
// category it points at: make().message() reads the freed string.
#include <string>
#include <system_error>
struct Cat : std::error_category {
  std::string tag = std::string("cat-category-name-long-enough-to-heap");
  const char *name() const noexcept override { return tag.c_str(); }
  std::string message(int) const override { return tag; }
};
std::error_code make() { Cat cat; return std::error_code(1, cat); }
int main() { return (int)make().message().size(); }
