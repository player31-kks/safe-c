// example: SCX0001
#include <vector>
void twice(std::vector<int> &v) {
  std::vector<int> copy = v;
  v.insert(v.end(), copy.begin(), copy.end());
}
