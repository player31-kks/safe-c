// example: SCX0212
#include <memory_resource>
#include <vector>
void fill(std::pmr::vector<int> &out) {
  std::pmr::vector<int> v;
  v.push_back(1);
  out = std::move(v);
}
