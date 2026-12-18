// expect: raw pointer passed to unchecked library function 'basic_string_view'; it may read or write past the end of the buffer [SCX0030]
// A length known only at run time is not checked against the bound.
#include <cstddef>
#include <string_view>
template <std::size_t N> std::size_t count_x(const char (&s)[N], std::size_t len) {
  std::size_t n = 0;
  for (char c : std::string_view(s, len))
    n += c == 'x';
  return n;
}
int main(int argc, char**) {
  static constexpr char kText[] = "xx";
  return (int)count_x(kText, 40 + (std::size_t)argc);
}
