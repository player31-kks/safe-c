// expect: this view class field points into the object itself; a view class is copied freely, and a copy would point into the old object [SCX0007]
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
  int get() const { return r; }
};
class __unsafe Inner {
  const int *p_;
public:
  __unsafe explicit Inner(IntRef x) : p_(&x.r) {}
  __unsafe int get() const { return *p_; }
};
class __unsafe Outer {
  std::vector<int> nums_ = std::vector<int>(1, 7);
  std::vector<Inner> items_;
public:
  void setup() { items_.emplace_back(nums_[0]); }
  void grow() { for (int i = 0; i < 20; i++) nums_.push_back(i); }
  int get() const { return items_.empty() ? 7 : items_[0].get(); }
};
int main() { Outer a; a.setup(); a.grow(); return a.get() - 7; }
