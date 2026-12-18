// expect: 'a[i]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
int f(int i) {
  int a[2] = {1, 2};
  return a[i];
}
