// expect: 'f' holds a borrow inside a class; the checker cannot follow a borrow kept inside a class [SCX0026]
#include <string>
#include <string_view>
#include <vector>
int main() { int x = 0; auto f = [&x] { ++x; }; auto g = f; g(); return x; }
