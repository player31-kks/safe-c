// expect: raw pointer passed to unchecked library function 'basic_string'; it may read or write past the end of the buffer [SCX0030]
// Default argument: a literal offset past its end, read as a C string.
#include <string>
size_t f(std::string s = std::string("ab" + 5)) { return s.size(); }
int main() { return f() == 77; }
