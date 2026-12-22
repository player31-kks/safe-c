// expect: variable 'a' is used uninitialized
int f(bool c) {
  int a;
  if (c)
    a = 1;
  asm("" : "+r"(a));
  return a;
}
