// expect: 'kTable[argc + 7]' indexes a C array or raw pointer; nothing checks that the index is in bounds [SCX0036]
// Where it is read, the table's bound is not known yet, so there is nothing
// to check the index against.
extern const char kTable[];
int main(int argc, char**) { return kTable[argc + 7]; }
extern const char kTable[] = "abc";
