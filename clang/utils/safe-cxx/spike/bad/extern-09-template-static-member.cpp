// expect: 'n' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A class template's static member, defined in another file.
template <class T> struct Counter { static T n; };
int main() { Counter<int>::n = 1; return Counter<int>::n; }
