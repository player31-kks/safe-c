// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <string>
#include <string_view>
// same() promises a copy with each lifetime parameter kept, and swaps them.
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  [[clang::lifetimes(key = a, val = b)]]
  Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
  [[clang::lifetimes(key = key, val = val)]] Entry same() const { return Entry(v, k); }
};
int main() {
  std::string owner = "key";
  std::string_view k;
  {
    std::string val = "a value long enough to live on the heap";
    k = Entry(owner, val).same().k;
  }
  std::string copy(k);
  std::puts(copy.c_str());
}
