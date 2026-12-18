// expect: field 'last' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
// example: SCX0014
#include <string>
struct Cache {
  const std::string *last = nullptr;
};
