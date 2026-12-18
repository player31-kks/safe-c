// expect: 'clear' is an explicit specialization of a member of the [[gsl::Owner]] class 'ownvec'; it is not the class's own code, but it would reach the fields that code keeps right [SCX0204]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): explicit specialization.
#include <ownvec.h>
template <> void ownvec<int>::clear() { }
int main() { ownvec<int> v; v.push_back(1); v.clear(); return 0; }
