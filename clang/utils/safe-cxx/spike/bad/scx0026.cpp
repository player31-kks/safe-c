// expect: 't' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
// example: SCX0026
#include <string>
#include <string_view>
#include <tuple>
int main() {
  std::string s = "abc";
  std::tuple<std::string_view> t{s};
  return (int)std::get<0>(t).size();
}
