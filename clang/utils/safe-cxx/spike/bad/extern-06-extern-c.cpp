// expect: 'g_flag' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// extern "C" declarations, alone and in a block.
extern "C" int g_flag;
extern "C" {
extern int g_other;
}
int main() { g_flag = 1; g_other = 2; return g_flag + g_other; }
