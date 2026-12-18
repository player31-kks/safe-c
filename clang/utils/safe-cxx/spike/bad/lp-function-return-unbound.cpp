// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <string>
#include <string_view>
// The contract says the result borrows from a; the body returns b.
[[clang::lifetimes(return = a)]]
std::string_view pick(const std::string &a, const std::string &b) { return b; }
int main() {
  std::string owner = "key";
  std::string_view v = pick(owner, std::string("a value long enough to live on the heap"));
  std::string copy(v);
  std::puts(copy.c_str());
}
