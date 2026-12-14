// expect: an argument that overlaps a mutable reference argument
// A lambda given to an algorithm grows the vector the algorithm walks.
#include <algorithm>
#include <vector>
int main() {
  std::vector<int> v(4);
  std::ranges::for_each(v, [&](int x) { v.push_back(x); });
}
