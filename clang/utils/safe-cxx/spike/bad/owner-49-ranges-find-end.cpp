// expect: a range whose begin() and end() may come from different containers
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): ranges find end.
#include <ownvec.h>
#include <algorithm>
int main() { ownvec<int> v; v.push_back(1); return *std::ranges::find(v, 7); }
