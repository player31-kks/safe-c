// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <string>
#include <string_view>
// key() promises the key and returns what value() hands out.
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  [[clang::lifetimes(key = a, val = b)]]
  Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
  [[clang::lifetimes(return = val)]] std::string_view value() const { return v; }
  [[clang::lifetimes(return = key)]] std::string_view key() const { return value(); }
};
int main() {
  std::string owner = "key";
  std::string_view k;
  {
    std::string val = "a value long enough to live on the heap";
    Entry e(owner, val);
    k = e.key();
  }
  std::string copy(k);
  std::puts(copy.c_str());
}
