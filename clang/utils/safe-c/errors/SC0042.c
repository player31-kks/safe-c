void run(void (*_Nonnull fn)(int *_Owned _Nullable));
static void take(int *_Nullable p) { (void)p; }
void f(void) { run(take); }
