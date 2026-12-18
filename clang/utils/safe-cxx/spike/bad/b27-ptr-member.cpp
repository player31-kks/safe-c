// expect: field 'p' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct P {
  int *p;
};
P f() {
  int a = 1;
  return P{&a};
}
