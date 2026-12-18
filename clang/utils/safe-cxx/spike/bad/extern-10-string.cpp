// expect: 'g_name' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// An extern mutable std::string.
#include <string>
extern std::string g_name;
int main() { g_name += "x"; return static_cast<int>(g_name.size()); }
