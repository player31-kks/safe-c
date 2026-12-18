// expect: 'g_tl' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// thread_local is refused where it is defined, so its extern is too.
extern thread_local int g_tl;
int main() { g_tl = 1; return g_tl; }
