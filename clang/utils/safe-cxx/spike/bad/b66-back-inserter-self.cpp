// expect: 'w' overlaps another argument the call can write through; the write could change or free what 'w' refers to [SCX0001]
#include <algorithm>
#include <iterator>
#include <vector>
void f(std::vector<int> &w) {
  std::copy(w.begin(), w.end(), std::back_inserter(w));
}
