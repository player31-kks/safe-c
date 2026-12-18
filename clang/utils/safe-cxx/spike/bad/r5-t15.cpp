// expect: raw pointer passed to unchecked library function 'strcmp'; it may read or write past the end of the buffer [SCX0030]
#include <cstring>
int main() { return std::strcmp(NULL, "a"); }
