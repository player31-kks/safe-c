// expect: 'v' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A thread_local container grown by a call the caller cannot see frees what a borrow points at.
#include <vector>
thread_local std::vector<int> v = {1};
void grow() {
  for (int i = 0; i < 100; ++i)
    v.push_back(i);
}
int main() {
  const int &r = v[0];
  grow();
  return r;
}
