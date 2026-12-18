// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
#include <algorithm>
#include <string>
#include <vector>
int main() {
  std::vector<int> v(4, 1), w(200, 0);
  for (int i = 0; i < 200; i++)
    w[i] = i % 2;
  std::string s(200, 'a'), t(3, 'a');
  return std::equal(s.begin(), s.end(), t.begin());
}
