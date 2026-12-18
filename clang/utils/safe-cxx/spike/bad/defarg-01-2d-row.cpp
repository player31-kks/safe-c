// expect: 'kG[1][idx()]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Default argument reads a row of a 2-D table past the whole table.
static constexpr char kG[2][3] = {{1, 2, 3}, {4, 5, 6}};
int idx() { return 5; }
int f(int c = kG[1][idx()]) { return c; }
int main() { return f() == 77; }
