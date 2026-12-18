// expect: 't' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
// example: SCX0026
#include <string>
#include <string_view>
#include <tuple>
int main() {
  std::string s = "abc";
  std::tuple<std::string_view> t{s};
  return (int)std::get<0>(t).size();
}
