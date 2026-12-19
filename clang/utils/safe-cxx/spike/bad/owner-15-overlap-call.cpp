// expect: 'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v[0]' refers to [SCX0001]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): overlap call.
#include <ownvec.h>
void g(ownvec<int> &v, int &x) { for (int i = 0; i < 64; ++i) v.push_back(i); x++; }
int main() { ownvec<int> v; v.push_back(1); g(v, v[0]); return v[0]; }
