// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// A pointer, not an array: its type says nothing about what is behind it.
#include <cstddef>
#include <string_view>
std::size_t count_x(const char* s) {
  std::size_t n = 0;
  for (char c : std::string_view(s, 8))
    n += c == 'x';
  return n;
}
int main() {
  static constexpr char kText[] = "xx";
  return (int)count_x(kText);
}
