// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <vector>
void f(std::vector<std::vector<int>> &g) {
  std::sort(g[0].begin(), g[1].end());
}
