// A field of a view class makes the class holding it a view class too, as if
// it were marked [[gsl::Pointer]]; its borrow joins the outer one.
#include <string>
#include <string_view>
#include <vector>
struct [[gsl::Pointer]] V {
  const std::string &s;
  V(const std::string &x) : s(x) {}
};
struct Owner {
  V v;
};
