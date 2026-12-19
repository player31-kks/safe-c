// expect: a destructor in view class 'V'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <string>
#include <string_view>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] V {
  std::string &s;
  explicit V(std::string &x [[LB]]) : s(x) {}
  ~V() {
    s = "b";
    s.shrink_to_fit();
  }
};
int main() {
  std::string s = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  std::string_view sv = "x";
  {
    V a(s);
    sv = s;
  }
  return sv[0];
}
