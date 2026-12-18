// expect: 't' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A table that is not const is written through the index, past its end.
static char t[4] = "abc";
int main(int argc, char**) {
  t[argc + 3] = 'x';
  return t[0];
}
