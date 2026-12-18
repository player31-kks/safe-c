// expect: 'rand' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// example: SCX0028
#include <cstdlib>
int main() { return std::rand() % 2; }
