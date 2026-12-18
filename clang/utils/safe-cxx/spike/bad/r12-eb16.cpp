// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <cstdio>
#include <vector>
int main() {
  std::vector<int> w{1, 2};
  std::vector<int> v{5, 4, 3, 2, 1, 9, 8, 7};
  std::vector<int> out(8);
  auto it = w.begin();
  std::rotate_copy(v.begin(), it, v.end(), out.begin());
  return out[0];
}
