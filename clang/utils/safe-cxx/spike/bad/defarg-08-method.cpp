// expect: 'kG[2][idx()]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Default argument of a member function, past a 2-D table.
static constexpr short kG[3][2] = {{1, 2}, {3, 4}, {5, 6}};
int idx() { return 3; }
struct A {
  int get(int c = kG[2][idx()]) const { return c; }
};
int main() { A a; return a.get() == 77; }
