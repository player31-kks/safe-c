// expect: 'Box' has a raw pointer field and its own destructor but no copy constructor, copy assignment, move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// An __unsafe class that frees a raw pointer in its destructor and lets the compiler write its copy: a double free.
class __unsafe Box {
  int* d;
public:
  __unsafe Box() : d(new int(7)) {}
  __unsafe ~Box() { delete d; }
};
int main() { Box a; Box b = a; return 0; }
