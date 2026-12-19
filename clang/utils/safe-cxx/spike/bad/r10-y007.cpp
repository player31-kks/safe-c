// expect: a destructor in view class 'V'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <span>
#include <vector>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] V {
  std::vector<int> &v;
  explicit V(std::vector<int> &x [[LB]]) : v(x) {}
  ~V() {
    v.clear();
    v.shrink_to_fit();
  }
};
V mk(std::vector<int> &v [[LB]]) { return V(v); }
int main() {
  std::vector<int> v{1, 2, 3};
  std::vector<int> w{1, 2, 3};
  auto it = w.begin();
  {
    V a = mk(v);
    it = v.begin();
  }
  return *it;
}
