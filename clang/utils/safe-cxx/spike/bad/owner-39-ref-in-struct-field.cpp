// expect: points into 'v'
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): ref in struct field.
#include <ownvec.h>
struct holder { int &r; };
int main() { ownvec<int> v; v.push_back(1); holder h{v[0]}; for (int i = 0; i < 64; ++i) v.push_back(i); return h.r; }
