// expect: this stores in a [[clang::lifetime(p)]] field a borrow the constructor's [[clang::lifetimes]] does not bind to p; callers would not keep it alive [SCX0008]
#include <cstdio>
#include <string>
#include <string_view>
// The contract binds only the key; the constructor stores b anyway.
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  [[clang::lifetimes(key = a)]]
  Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
};
int main() {
  std::string owner = "key";
  Entry e(owner, std::string("a value long enough to live on the heap"));
  std::string copy(e.v);
  std::puts(copy.c_str());
}
