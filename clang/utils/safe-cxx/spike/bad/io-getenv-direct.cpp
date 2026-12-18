// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
// getenv straight into a std::string: null when the variable is unset.
#include <cstdlib>
#include <string>
int main() {
  std::string s = std::getenv("SAFECXX_UNSET");
  return (int)s.size();
}
