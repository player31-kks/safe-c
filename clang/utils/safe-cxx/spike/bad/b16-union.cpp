// expect: a union is not allowed
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
union U {
  int *p;
  long n;
};
int f() {
  U u;
  u.n = 4;
  return *u.p;
}
