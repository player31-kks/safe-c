// expect: 'g' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
std::vector<int> g{1};
int f() {
  int &x = g[0];
  g.push_back(2);
  return x;
}
