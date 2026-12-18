// example: SCX0211
#include <memory_resource>
#include <string>
#include <vector>
std::pmr::vector<std::pmr::string> make() {
  std::pmr::vector<std::pmr::string> v;
  v.emplace_back("on the default resource");
  return v;
}
