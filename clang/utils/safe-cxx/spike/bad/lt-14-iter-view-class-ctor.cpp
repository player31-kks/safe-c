// expect: this range's two iterators may come from different containers; a loop from one to the other could run off the end [SCX0003]
// A view class whose constructor takes the ends by different types.
#include <vector>
#include <iterator>
#include <functional>
#include <utility>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
using It = std::vector<int>::iterator;
using CIt = std::vector<int>::const_iterator;
class [[gsl::Pointer]] Range {
  It b_; It e_;
public:
  Range(It b, const It &e) : b_(b), e_(e) {}
  __unsafe std::vector<int> copy() const {
    std::vector<int> out;
    std::copy(b_, e_, std::back_inserter(out));
    return out;
  }
};
int main() {
  std::vector<int> a(2, 1), c(64, 2);
  Range r(a.begin(), c.end());
  return (int)r.copy().size();
}
