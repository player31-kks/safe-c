// expect: 'std::ref(v[0])' is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): element ref.
#include <ownvec.h>
#include <functional>
#include <thread>
void bump(int &x) { for (int i = 0; i < 1000; ++i) ++x; }
int main() { ownvec<int> v; v.push_back(0); { std::jthread t(bump, std::ref(v[0])); bump(v[0]); } return v[0] & 1; }
