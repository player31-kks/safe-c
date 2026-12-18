// expect: 'p' is forwarded to a constructor as a pointer, string literal or iterator; the checker cannot see what the new object keeps of it [SCX0032]
// example: SCX0032
#include <string>
#include <vector>
void add(std::vector<std::string> &v, const char *p) { v.emplace_back(p); }
