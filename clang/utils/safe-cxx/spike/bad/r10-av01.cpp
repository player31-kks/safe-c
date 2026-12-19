// expect: a field of class type in view class 'V'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#define CAT(a, b) a##b
#define LB CAT(cla, ng)::lifetimebound
struct [[gsl::Pointer]] V {
  std::array<std::string_view, 1> arr;
  explicit V(std::string_view s [[LB]]) : arr{s} {}
  void set(std::string_view s) { arr[0] = s; }
  char first() const { return arr[0][0]; }
};
int main() {
  std::string a = "x";
  V v(a);
  {
    std::string t = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    v.set(t);
  }
  return v.first();
}
