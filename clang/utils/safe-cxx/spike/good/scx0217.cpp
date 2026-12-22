// example: SCX0217
#include <string>
#include <utility>
#include <vector>
size_t add(std::vector<std::string> &names, std::string name) {
  size_t size = name.size();
  names.push_back(std::move(name));
  return size;
}
