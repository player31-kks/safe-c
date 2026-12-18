// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// The constant length is one past the array: the view reads beyond it.
#include <cstddef>
#include <string_view>
template <std::size_t N> std::size_t count_x(const char (&s)[N]) {
  std::size_t n = 0;
  for (char c : std::string_view(s, N + 1))
    n += c == 'x';
  return n;
}
int main() {
  static constexpr char kText[] = "xx";
  return (int)count_x(kText);
}
