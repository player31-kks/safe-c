// expect: 'v.begin() + 1' overlaps another argument the call can write through; the write could change or free what 'v.begin() + 1' refers to [SCX0001]
// The output starts one element in: the last result lands past the end.
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v(4, 1);
  std::transform(v.begin(), v.end(), v.begin() + 1, [](int x) { return x + 1; });
  return v[0];
}
