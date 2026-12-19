// expect: a destructor in view class 'B'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <vector>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] B {
  const std::vector<int> &c;
  explicit B(const std::vector<int> &x [[LB]]) : c(x) {}
  virtual ~B() {}
  virtual int f() const { return 0; }
};
struct [[gsl::Pointer]] D : B {
  std::vector<int> &m;
  D(const std::vector<int> &x [[LB]], std::vector<int> &y [[LB]])
      : B(x), m(y) {}
  int f() const override {
    m.clear();
    m.shrink_to_fit();
    return 1;
  }
};
int main() {
  std::vector<int> c{1};
  std::vector<int> v{1, 2, 3};
  D d(c, v);
  auto it = v.begin();
  int z = d.B::f() + static_cast<const B &>(d).f();
  return *it + z;
}
