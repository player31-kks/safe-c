// expect: raw pointer passed to unchecked library function 'atoi'; it may read or write past the end of the buffer [SCX0030]
#include <cstdlib>
int main() { return std::atoi(nullptr); }
