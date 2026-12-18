// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): capture ref.
#include <ownvec.h>
#include <thread>
int main() { ownvec<int> v; v.push_back(1); { std::jthread t([&v] { for (int i = 0; i < 1000; ++i) v.push_back(i); }); for (int i = 0; i < 1000; ++i) v.push_back(i); } return int(v.size() & 1); }
