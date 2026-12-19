// expect: 'str' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'str' refers to [SCX0001]
// Merge point: a lambda. A capture and a parameter of the call meet in the
// body, which takes them to be apart.
#include <cstdio>
#include <string>
#include <string_view>

int main() {
  std::string str(64, 'a');
  [&str](std::string_view sv) {
    str.append(100000, 'b');
    printf("%c\n", sv[3]);
  }(str);
}
