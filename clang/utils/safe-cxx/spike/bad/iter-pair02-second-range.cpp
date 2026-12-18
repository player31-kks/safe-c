// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
// The second of two ranges given ends from different containers.
#include <vector>
void merge(std::vector<int>::const_iterator a, std::vector<int>::const_iterator b,
           std::vector<int>::const_iterator c, std::vector<int>::const_iterator d);
void func(const std::vector<int> &x, const std::vector<int> &y) {
  merge(x.begin(), x.end(), y.begin(), x.end());
}
int main() {}
