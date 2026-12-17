// expect: writing a std::string through []
#include <cstring>
#include <string>
int main() {
  std::string s(23, 'a');
  s.operator[](s.size()) = 'b';
  return std::strlen(s.c_str());
}
