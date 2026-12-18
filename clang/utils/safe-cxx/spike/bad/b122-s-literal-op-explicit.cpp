// expect: 'operator""s' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <string>
using namespace std::literals;
int main() {
  std::string v = operator""s("ab", 64);
  return (int)v[40];
}
