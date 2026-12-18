// expect: raw pointer passed to unchecked library function 'strlen'; it may read or write past the end of the buffer [SCX0030]
#include <cstring>
int main() { return (int)std::strlen(nullptr); }
