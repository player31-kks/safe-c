// expect: [SCX0225]
// example: SCX0225
#include <vector>
int get(const std::vector<int> &v, unsigned i) {
  [[assume(i < 4)]];
  return v[i];
}
