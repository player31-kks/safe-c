// expect: this argument overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what this argument refers to [SCX0001]
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::stringstream os;
  os << std::string(40, 'a');
  std::vector<int> w(500, 12345);
  std::transform(w.begin(), w.end(), std::ostream_iterator<int>(os),
                 [sv = os.view()](int x) { return x + sv[0]; });
  printf("%zu\n", os.view().size());
}
