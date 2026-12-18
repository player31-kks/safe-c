// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <memory>
#include <numeric>
#include <vector>
int main() {
  std::vector<int> v(4, 1), w(200, 0);
  for (int i = 0; i < 200; i++)
    w[i] = i;
  return (int)((int)std::equal(w.begin(), w.end(), v.begin()));
}
