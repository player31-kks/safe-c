// expect: [SCX0222]
// example: SCX0222
#include <safe/generator.hpp>
#include <string>
#include <string_view>
safe::generator<std::string_view> names() {
  std::string s = "Ada Lovelace";
  co_yield std::string_view(s);
}
