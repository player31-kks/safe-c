// expect: a destructor in view class 'Name'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
// example: SCX0019
#include <string_view>
class [[gsl::Pointer]] Name {
  std::string_view s_;
public:
  explicit Name(std::string_view s) : s_(s) {}
  ~Name() {}
};
