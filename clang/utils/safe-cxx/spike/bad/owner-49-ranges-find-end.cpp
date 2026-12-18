// expect: this class's begin() and end() may come from different containers; a loop from one to the other could run off the end [SCX0037]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): ranges find end.
#include <ownvec.h>
#include <algorithm>
int main() { ownvec<int> v; v.push_back(1); return *std::ranges::find(v, 7); }
