// expect: an argument that overlaps a mutable reference argument is not allowed in Safe C++
// An iterator and a reverse_iterator into one vector, passed to one function:
// clearing through b frees the buffer r (taken through a) points into.
#include <iterator>
#include <vector>
struct A {
  std::vector<int> m;
};
using It = std::vector<A>::iterator;
void f(It a, std::reverse_iterator<It> b) {
  a->m.push_back(7);
  auto &r = a->m[0];
  b->m.clear();
  b->m.shrink_to_fit();
  r = 9;
}
int main() {
  std::vector<A> v(1);
  f(v.begin(), v.rbegin());
}
