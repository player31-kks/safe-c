// expect: the result of 'e.k' points into 'keys', which a later call may move or free before the result of 'e.k' is used
#include <vector>
#include <cstdio>
#include <string>
#include <string_view>
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
  [[clang::lifetimes(key = a, val = b)]]
  Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
  [[clang::lifetimes(return = key)]] std::string_view key() const { return k; }
  [[clang::lifetimes(return = val)]] std::string_view value() const { return v; }
};
[[clang::lifetimes(key = a, val = b)]]
Entry make(const std::string &a, const std::string &b) { return Entry(a, b); }
// Growing the vector moves the short keys (stored inside the strings), so the
// key the entry borrows is gone; the value's source is untouched.
int main() {
  std::vector<std::string> keys;
  keys.reserve(1);
  keys.push_back("k1");
  std::string owner = "a value long enough to live on the heap";
  Entry e = make(keys[0], owner);
  keys.push_back("k2");
  std::string copy(e.k);
  std::puts(copy.c_str());
}
