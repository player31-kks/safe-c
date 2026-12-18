// expect: taking the address of an object is not allowed; the checker follows references, not raw pointers, so it would not see the pointer outlive the object [SCX0056]
// errno is read or set, never kept as a pointer.
#include <cerrno>
int main() {
  int *p = &errno;
  return *p;
}
