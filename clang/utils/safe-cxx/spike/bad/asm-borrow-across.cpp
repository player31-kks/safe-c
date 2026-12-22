// expect: 'b' points into 'v', which a later call may move or free before 'b' is used
#include <vector>
int f(std::vector<int> &v) {
  const int &b = v[0];
  v.clear();
  int n = 1;
  asm volatile("" : "+r"(n) : : "memory");
  return b + n;
}
