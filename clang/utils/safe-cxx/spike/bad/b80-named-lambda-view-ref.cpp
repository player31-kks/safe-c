// expect: 'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives [SCX0026]
#include <string>
#include <string_view>
#include <vector>
int main() { std::string s = "ab"; std::string_view sv = s; auto f = [&sv] { return sv.size(); }; s += std::string(100, (char)120); return (int)f(); }
