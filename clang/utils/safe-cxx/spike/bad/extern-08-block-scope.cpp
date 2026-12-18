// expect: 'g_count' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// An extern declaration inside a function.
int main() {
  extern int g_count;
  g_count = g_count + 1;
  return g_count;
}
