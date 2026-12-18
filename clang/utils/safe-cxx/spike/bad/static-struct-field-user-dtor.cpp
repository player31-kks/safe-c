// expect: static 'kO' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
// A field whose type has a user destructor runs it when the outer static dies.
#include <string>
struct Inner {
  std::string s;
  ~Inner() {}
};
struct Outer {
  Inner in;
  double v = 0;
};
static const Outer kO{{"x"}, 1.0};
int main() { return (int)kO.v - 1; }
