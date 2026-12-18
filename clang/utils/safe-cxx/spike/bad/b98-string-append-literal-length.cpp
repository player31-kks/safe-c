// expect: raw pointer passed to unchecked library function 'append'; it may read or write past the end of the buffer [SCX0030]
#include <string>
int main() {
  std::string s;
  s.append("ab", 10);
  return (int)s.size();
}
