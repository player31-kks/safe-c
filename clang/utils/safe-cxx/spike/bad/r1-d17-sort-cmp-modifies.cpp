// expect: '&' overlaps another argument the call can write through; the write could change or free what '&' refers to [SCX0001]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v(100);
  std::vector<int> &w = v;
  std::sort(v.begin(), v.end(), [&](int a, int b) {
    w.resize(1000);
    return a < b;
  });
}
