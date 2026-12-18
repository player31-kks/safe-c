// expect: 'operator~' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// r22: an unmarked global operator in a system header was allowed as an operator.
#include <vector>
#include <r22/mb2.h>
int main() { std::vector<int> v(4); return *~v; }
