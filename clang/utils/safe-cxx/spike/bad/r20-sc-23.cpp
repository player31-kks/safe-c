// expect: this variable's destructor may read a borrow of a variable declared after it; on every exit the later variable is destroyed first [SCX0010]
// Blind round 20: a scalar argument converted to a view-class constructor parameter (W(IntRef) from an int) lends its address.
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#include <vector>
#include <memory>
#include <optional>
#include <utility>
struct [[gsl::Pointer]] IntRef {
  const int &r;
  IntRef(const int &x) : r(x) {}
};
class __unsafe Inner {
  const int *p_;
public:
  __unsafe explicit Inner(IntRef x) : p_(&x.r) {}
  __unsafe int get() const { return *p_; }
};
int main() { std::shared_ptr<Inner> p; { int n = 5; p = std::make_shared<Inner>(n); } return p ? p->get() - 5 : 0; }
