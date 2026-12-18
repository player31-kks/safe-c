// example: SCX0026
#include <string>
#include <string_view>
int main() {
  std::string s = "abc";
  std::string_view v = s;
  return (int)v.size();
}
