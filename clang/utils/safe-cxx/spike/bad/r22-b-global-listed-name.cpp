// expect: 'get' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// r22: an unmarked global function in a system header was vouched for by scope alone, and 'get' is a listed name.
#include <vector>
#include <r22/mb.h>
int main() { std::vector<int> v(4); return *get(v); }
