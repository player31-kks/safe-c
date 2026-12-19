// expect: a copy or move constructor in view class 'V'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <span>
#include <vector>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] V {
  std::vector<int> &v;
  explicit V(std::vector<int> &x [[LB]]) : v(x) {}
  std::vector<int> &get() const [[LB]] { return v; }
  V(const V &o) : V(o.get()) {
    v.clear();
    v.shrink_to_fit();
  }
};
int main() {
  std::vector<int> v{1, 2, 3};
  V a(v);
  auto it = v.begin();
  V b = a;
  return *it;
}
