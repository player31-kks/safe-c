// expect: changing what a view class borrows
// flags: -ferror-limit=0
// Ask 08 hostile: a string_view twelve classes deep still holds a borrow.
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
struct L0 {
  std::string_view v;
};
struct L1 {
  L0 a;
};
struct L2 {
  L1 a;
};
struct L3 {
  L2 a;
};
struct L4 {
  L3 a;
};
struct L5 {
  L4 a;
};
struct L6 {
  L5 a;
};
struct L7 {
  L6 a;
};
struct L8 {
  L7 a;
};
struct L9 {
  L8 a;
};
struct L10 {
  L9 a;
};
struct L11 {
  L10 a;
};
int main() {
  L11 x;
  {
    std::string s(40, 0x61);
    x.a.a.a.a.a.a.a.a.a.a.a.v = s;
  }
  return x.a.a.a.a.a.a.a.a.a.a.a.v[3];
}
