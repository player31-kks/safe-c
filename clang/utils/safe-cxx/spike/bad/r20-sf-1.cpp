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
  int count_ = 7;
  std::vector<Inner> items_;
public:
  void setup() { items_.emplace_back(count_); }
  int get() const { return items_.empty() ? 7 : items_[0].get(); }
};
int main() { std::unique_ptr<Outer> p; { Outer a; a.setup(); p = std::make_unique<Outer>(std::move(a)); } return p ? p->get() - 7 : 0; }
