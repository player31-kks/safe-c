// expect: 'v' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
// Checked code misusing a trusted [[gsl::Owner]] container (include/ownvec.h): views into dead strings.
#include <ownvec.h>
#include <string>
#include <string_view>
int main() { ownvec<std::string_view> v; { std::string s(40, 'z'); v.push_back(s); } return v[0][10]; }
