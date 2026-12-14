// expect: the range-for loop's iterator points into 'v', which a later call may move or free
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
void f() {
  std::vector<int> v{1, 2};
  for (int &x : v)
    v.push_back(x);
}
