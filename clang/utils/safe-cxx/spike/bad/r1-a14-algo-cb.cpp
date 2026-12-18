// expect: '&' overlaps another argument the call can write through; the write could change or free what '&' refers to [SCX0001]
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  std::for_each(v.begin(), v.end(), [&](int &x) {
    v.resize(1000);
    x = 1;
  });
}
