// expect: raw pointer passed to unchecked library function 'read'; it may read or write past the end of the buffer [SCX0030]
// istream::read past the end of the buffer.
#include <fstream>
#include <string>
int main() {
  std::ifstream in("/etc/hosts");
  std::string s(4, ' ');
  in.read(s.data(), 1000);
  return 0;
}
