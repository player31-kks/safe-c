// expect: 'kG[1][idx()]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Inherited constructor with an unchecked default argument.
static constexpr char kG[2][3] = {{1, 2, 3}, {4, 5, 6}};
int idx() { return 5; }
struct B { int v = 0; B(int c = kG[1][idx()]) : v(c) {} };
struct D : B { using B::B; };
int main() { D d; return d.v == 77; }
