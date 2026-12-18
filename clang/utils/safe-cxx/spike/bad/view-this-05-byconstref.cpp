// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
#include <vector>
#include <functional>
#include <string>
struct [[gsl::Pointer]] VR {
  std::vector<int>& v_;
  VR(std::vector<int>& v) : v_(v) {}
  void push(int x) { v_.push_back(x); }
  void cpush(int x) const { v_.push_back(x); }
  void operator()(int x) const { v_.push_back(x); }
  int go() const { const int& r = v_[0]; f(*this); return r; }
static void f(const VR& v) { v.cpush(1); }};
int main() { std::vector<int> a(3, 1); a.shrink_to_fit(); VR x(a); return x.go(); }
