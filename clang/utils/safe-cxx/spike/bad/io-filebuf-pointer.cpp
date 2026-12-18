// expect: raw pointer passed to unchecked library function 'operator<<'; it may read or write past the end of the buffer [SCX0030]
// A stream's raw buffer pointer handed to another stream.
#include <fstream>
#include <sstream>
int main() {
  std::ostringstream out;
  {
    std::ifstream in("/etc/hosts");
    out << in.rdbuf();
  }
  return 0;
}
