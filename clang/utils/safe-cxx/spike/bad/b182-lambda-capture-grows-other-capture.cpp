// expect: '&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what '&' refers to [SCX0001]
// A lambda given to an algorithm grows one capture while another capture
// points into it: the captures are arguments of the call, compared pairwise.
#include <algorithm>
#include <cstdio>
#include <vector>
int main() {
  std::vector<int> v(1, 7), w(4);
  v.shrink_to_fit();
  int &e = v[0];
  std::for_each(w.begin(), w.end(), [&](int) {
    v.push_back(1);
    printf("%d\n", e);
  });
}
