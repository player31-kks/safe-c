// example: SCX0212
#include <memory_resource>
#include <vector>
// The caller's vector may be on another arena.
void fill(std::pmr::vector<int> &out) {
  std::pmr::vector<int> v;
  v.push_back(1);
  out.swap(v);
}
// expect: these std::pmr containers may be on different memory resources; swapping, splicing or merging them would then be undefined behavior [SCX0212]
