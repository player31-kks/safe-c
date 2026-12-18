// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <string>
#include <string_view>
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  [[clang::lifetimes(key = a, val = b)]]
  Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
};
// The function promises key from a and value from b, and builds the entry
// the other way round.
[[clang::lifetimes(key = a, val = b)]]
Entry make(const std::string &a, const std::string &b) { return Entry(b, a); }
int main() {
  std::string owner = "key";
  Entry e = make(owner, std::string("a value long enough to live on the heap"));
  std::string copy(e.k);
  std::puts(copy.c_str());
}
