// expect: static 'kD' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// A base class destructor the user wrote runs too.
#include <string>
struct Base {
  std::string s;
  ~Base() {}
};
struct Derived : Base {
  int n = 0;
};
static const Derived kD{{"x"}, 1};
int main() { return kD.n - 1; }
