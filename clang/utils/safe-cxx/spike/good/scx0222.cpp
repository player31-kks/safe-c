// example: SCX0222
#include <safe/generator.hpp>
#include <string>
safe::generator<std::string> names() {
  std::string s = "Ada Lovelace";
  co_yield s;
}
