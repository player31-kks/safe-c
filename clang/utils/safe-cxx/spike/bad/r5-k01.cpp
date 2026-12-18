// expect: '*k' overlaps another argument the call can write through; the write could change or free what '*k' refers to [SCX0001]
#include <vector>
int main() {
  std::vector<int> v(10, 1);
  auto it = v.begin();
  auto k = it + 0;
  v.assign(1000, *k);
  return v[999];
}
