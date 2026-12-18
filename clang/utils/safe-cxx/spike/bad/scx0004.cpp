// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
// example: SCX0004
#include <vector>
struct S {
  std::vector<int> v{1};
  int go() {
    auto grow = [this] { v.push_back(1); };
    int &r = v.at(0);
    grow();
    return r;
  }
};
