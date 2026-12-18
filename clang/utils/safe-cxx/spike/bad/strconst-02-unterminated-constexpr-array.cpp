// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
// A constexpr char array not initialized from a literal need not end in NUL:
// std::string reads past it.
#include <string>
constexpr char kNoNul[] = {'a', 'b', 'c'};
int main() {
  std::string s(kNoNul);
  return (int)s.size();
}
