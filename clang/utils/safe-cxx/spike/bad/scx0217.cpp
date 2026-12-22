// expect: [SCX0217]
// example: SCX0217
#include <string>
#include <utility>
#include <vector>
size_t add(std::vector<std::string> &names, std::string name) {
  names.push_back(std::move(name));
  return name.size();
}
