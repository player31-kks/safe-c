// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// A length past the array's bound reads beyond it.
#include <string_view>
int main() {
  const char buf[] = "hi";
  std::string_view sv(buf, 10);
  return sv[9];
}
