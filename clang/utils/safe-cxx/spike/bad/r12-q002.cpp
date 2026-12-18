// expect: static 'b' has a destructor that may run user code; at exit it may read a static that is already destroyed [SCX0025]
#include <stdexcept>
#include <string>
extern const std::runtime_error b;
const std::string a = b.what();
const std::runtime_error b("boom");
int main() { return a.size(); }
