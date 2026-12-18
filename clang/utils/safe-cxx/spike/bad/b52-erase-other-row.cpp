// expect: this iterator may not come from the container the call works on; the call could walk past that container's end [SCX0002]
#include <algorithm>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <vector>
void f(std::vector<std::vector<int>> &g) {
  auto it = g[1].begin();
  g[0].erase(it);
}
