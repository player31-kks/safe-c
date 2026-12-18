// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
// first, middle, last: only the first pair is paired.
#include <vector>
#include <iterator>
#include <functional>
#include <utility>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
using It = std::vector<int>::iterator;
using CIt = std::vector<int>::const_iterator;
__unsafe static std::vector<int> grab(It b, It m, It e) {
  std::vector<int> out;
  std::copy(m, e, std::back_inserter(out));
  std::copy(b, m, std::back_inserter(out));
  return out;
}
int main() {
  std::vector<int> a(2, 1), c(64, 2);
  return (int)grab(a.begin(), a.end(), c.end()).size();
}
