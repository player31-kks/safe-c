// expect: building a view class without its constructor
// A reference to a std::array as a field makes a view class, and building it
// without a constructor is refused (the compiler used to crash here, checking
// whether the field needs a default).
#include <array>
struct R {
  const std::array<int, 3> &value;
};
int main() {
  std::array<int, 3> a{1, 2, 3};
  R r{a};
  return r.value[0];
}
