// expect: 'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'v[0]' refers to [SCX0001]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): push back own element.
#include <ownvec.h>
#include <string>
int main() { ownvec<std::string> v; v.push_back(std::string(50, 'a')); v.push_back(v[0]); v.push_back(v[0]); return int(v[2].size()); }
