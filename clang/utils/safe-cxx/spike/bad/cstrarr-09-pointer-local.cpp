// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
// A pointer variable from the array is not the array: it can be moved past the terminator.
#include <string>
int main() {
  const char buf[] = "hi";
  const char *p = buf;
  std::string s(p);
  return (int)s.size();
}
