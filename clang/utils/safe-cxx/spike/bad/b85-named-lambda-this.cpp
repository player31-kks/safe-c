// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
#include <string>
#include <string_view>
#include <vector>
struct S { std::vector<int> v; int go() { auto f = [this] { v.push_back(1); }; int& r = v.at(0); f(); return r; } }; int main() { S s; s.v.push_back(1); return s.go(); }
