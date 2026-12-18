// expect: 'std::ref(v)' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): std ref.
#include <ownvec.h>
#include <functional>
#include <thread>
void grow(ownvec<int> &v) { for (int i = 0; i < 1000; ++i) v.push_back(i); }
int main() { ownvec<int> v; { std::jthread t(grow, std::ref(v)); grow(v); } return int(v.size() & 1); }
