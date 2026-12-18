// expect: 'g_table' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// An extern mutable std::array.
#include <array>
extern std::array<int, 4> g_table;
int main() { g_table[0] = 1; return g_table[0]; }
