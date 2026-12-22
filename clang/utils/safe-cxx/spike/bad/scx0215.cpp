// expect: [SCX0215]
// example: SCX0215
#include <string>
#include <string_view>
std::string_view name() {
  std::string s = "Ada Lovelace";
  return s;
}
