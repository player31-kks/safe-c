// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
// A const array built from a brace list has no terminator.
#include <string>
int main() {
  const char buf[2] = {'h', 'i'};
  std::string s(buf);
  return (int)s.size();
}
