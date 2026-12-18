// expect: 'n' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A static data member declared in the class and defined in another file.
struct Counter { static int n; };
int main() { Counter::n = Counter::n + 1; return Counter::n; }
