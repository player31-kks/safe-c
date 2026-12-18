// expect: 'count' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// example: SCX0024
int count = 0;
int bump() { return ++count; }
