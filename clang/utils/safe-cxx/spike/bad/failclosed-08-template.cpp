// expect: 'ec' points into 'cats', which a later call may move or free before 'ec' is used
// A function declared with no body that returns a std::error_code given a template parameter that is a container of categories:
// the code may point at a category the argument owns, so freeing that
// category leaves the code dangling. A type that can hold a category at any
// depth is borrowed.
#include <string>
#include <system_error>
#include <vector>
struct Cat : std::error_category {
  std::string tag = std::string("cat-category-name-long-enough-to-heap");
  const char *name() const noexcept override { return "cat"; }
  std::string message(int) const override { return tag; }
};
template <class T> std::error_code pick(T &t);
int main() {
  std::vector<Cat> cats(1);
  std::error_code ec = pick(cats);
  cats.clear();
  return (int)ec.message().size();
}
