// expect: '&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what '&' refers to [SCX0001]
#include <algorithm>
#include <unordered_map>
int main() {
  std::unordered_map<int, int> m{{1, 1}, {2, 2}};
  std::unordered_map<int, int> &a = m;
  int s = 0;
  std::for_each(m.begin(), m.end(), [&](auto &kv) {
    a.clear();
    s += kv.second;
  });
  return s;
}
