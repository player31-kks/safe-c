// expect: 'v.data()' is forwarded to a constructor as a pointer, string literal or iterator; the checker cannot see what the new object keeps of it [SCX0032]
// A format argument may be a literal or a c_str(), not a buffer without a NUL.
#include <print>
#include <vector>
int main() {
  std::vector<char> v{'a', 'b'};
  std::println("{}", v.data());
}
