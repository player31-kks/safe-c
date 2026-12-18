// expect: 'kGrid[1][argc + 3]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// A row of a 2-D table: indexing the row is indexing an array that is not a
// named static, and here runs off the whole table.
static constexpr char kGrid[2][3] = {{1, 2, 3}, {4, 5, 6}};
int main(int argc, char**) { return kGrid[1][argc + 3]; }
