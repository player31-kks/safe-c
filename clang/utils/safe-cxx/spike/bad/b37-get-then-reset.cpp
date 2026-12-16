// expect: the result of '*raw' points into 'p', which a later call may move or free before the result of '*raw' is used
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
int f() {
  auto p = std::make_unique<int>(1);
  int *raw = p.get();
  p.reset();
  return *raw;
}
