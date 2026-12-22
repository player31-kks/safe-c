// expect: an owning field in a view class is not allowed
#include <string>
#include <string_view>
struct [[gsl::Pointer]] token {
  std::string_view text;
  std::string copy;
};
