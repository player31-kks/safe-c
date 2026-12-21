// expect: 'inc' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <string>
#include <string_view>
#include <vector>
template <class F> void run(F f) { f(); } int main() { int x = 0; auto inc = [&x] { ++x; }; run(inc); return x; }
