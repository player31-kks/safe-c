// expect: a virtual method in view class 'B'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <array>
#include <span>
#include <vector>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] B {
  const std::vector<int> &c;
  explicit B(const std::vector<int> &x [[LB]]) : c(x) {}
  virtual std::span<const int> get() const [[LB]] { return c; }
};
struct [[gsl::Pointer]] D : B {
  std::array<int, 4> arr{7, 7, 7, 7};
  explicit D(const std::vector<int> &x [[LB]]) : B(x) {}
  std::span<const int> get() const [[LB]] override { return arr; }
};
std::span<const int> pick(const B &b [[LB]]) { return b.get(); }
int main() {
  std::vector<int> c{1, 2, 3, 4};
  std::span<const int> sp(c);
  {
    D d(c);
    sp = pick(d);
  }
  return sp[0];
}
