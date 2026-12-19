// expect: a field of class type in view class 'Named'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <string>
#include <string_view>
class [[gsl::Pointer]] Named {
  std::string_view src_;
  std::string name_ = "name";
public:
  explicit Named(std::string_view s) : src_(s) {}
  std::string_view name() const { return name_; }
};
int main() {
  std::string s = "ab";
  std::string_view n = Named(s).name();
  return (int)n.size();
}
