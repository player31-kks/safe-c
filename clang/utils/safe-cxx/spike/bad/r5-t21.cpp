// expect: raw pointer passed to unchecked library function 'strtol'; it may read or write past the end of the buffer [SCX0030]
#include <cstdlib>
int main() { return (int)std::strtol(nullptr, nullptr, 10); }
