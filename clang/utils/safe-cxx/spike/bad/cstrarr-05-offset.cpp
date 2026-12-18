// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// Pointer arithmetic on the decayed array stays refused.
#include <string_view>
int main() {
  const char buf[] = "hi";
  std::string_view sv(buf + 5);
  return (int)sv.size();
}
