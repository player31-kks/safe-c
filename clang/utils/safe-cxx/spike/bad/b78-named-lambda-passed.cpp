// expect: 'inc' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <string>
#include <string_view>
#include <vector>
template <class F> void run(F f) { f(); } int main() { int x = 0; auto inc = [&x] { ++x; }; run(inc); return x; }
