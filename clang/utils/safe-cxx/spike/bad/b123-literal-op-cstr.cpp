// expect: 'operator""s' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <string>
using namespace std::literals;
int main() {
  std::string t(8, 'a');
  std::string v = operator""s(t.c_str(), 200);
  return (int)v[100];
}
