// expect: 'kG[1][idx()]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Default argument of a function template, past a 2-D table.
static constexpr int kG[2][2] = {{1, 2}, {3, 4}};
int idx() { return 4; }
template <class T> T f(T c = kG[1][idx()]) { return c; }
int main() { return f<int>() == 77; }
