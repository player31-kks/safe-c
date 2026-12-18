// example: SCX0019
#include <string_view>
class [[gsl::Pointer]] Name {
  std::string_view s_;
public:
  explicit Name(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
