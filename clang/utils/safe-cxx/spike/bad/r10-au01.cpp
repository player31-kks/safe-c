// expect: a field of class type in view class 'W'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <array>
#include <span>
#include <vector>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] W {
  const std::vector<int> &c;
  std::array<int, 4> arr{7, 7, 7, 7};
  explicit W(const std::vector<int> &x [[LB]]) : c(x) {}
  std::span<const int> get() const [[LB]] { return arr; }
};
struct [[gsl::Pointer]] V {
  W w;
  explicit V(W x [[LB]]) : w(x) {}
  std::span<const int> get() const [[LB]] { return w.get(); }
};
int main() {
  std::vector<int> c{1, 2, 3, 4};
  std::span<const int> sp(c);
  {
    V d{W(c)};
    sp = d.get();
  }
  return sp[0];
}
