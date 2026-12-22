// expect: [SCX0218]
// The callee may not set x.
static void maybeSet(int &x, bool set) {
  if (set)
    x = 7;
}
int main() {
  int x;
  maybeSet(x, false);
  return x;
}
