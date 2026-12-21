// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
// example: SCX0022
#include <vector>
void first(std::vector<int> &v, std::vector<int>::iterator &out) { out = v.begin(); }
