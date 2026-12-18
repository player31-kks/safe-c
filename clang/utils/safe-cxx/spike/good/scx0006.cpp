// example: SCX0006
#include <string>
#include <string_view>
class [[gsl::Pointer]] Src {
  std::string_view s_;
public:
  explicit Src(std::string_view s) : s_(s) {}
  std::string_view get() const { return s_; }
};
std::string pick(const std::string &a, const Src &b) {
  if (a.empty())
    return std::string(b.get());
  return a;
}
