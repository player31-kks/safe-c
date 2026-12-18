// expect: raw pointer passed to unchecked library function 'atoi'; it may read or write past the end of the buffer [SCX0030]
// example: SCX0030
#include <cstdlib>
int parse(const char *p) { return std::atoi(p); }
