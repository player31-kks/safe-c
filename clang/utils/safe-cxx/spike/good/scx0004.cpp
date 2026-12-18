// example: SCX0004
#include <vector>
struct S {
  std::vector<int> v{1};
  void grow() { v.push_back(1); }
  int go() {
    grow();
    int &r = v.at(0);
    return r;
  }
};
