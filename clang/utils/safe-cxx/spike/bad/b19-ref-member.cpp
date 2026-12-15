// expect: stack memory associated with local variable 'a' is returned
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct H {
  int &r;
};
H f() {
  int a = 1;
  return H{a};
}
