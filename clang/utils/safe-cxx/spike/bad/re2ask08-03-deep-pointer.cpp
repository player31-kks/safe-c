// expect: field 'p' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
// Ask 08 hostile: a raw pointer field reached through nine owners.
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
struct P {
  int *p;
};
struct A1 {
  std::unique_ptr<P> u;
};
struct A2 {
  std::vector<A1> v;
};
struct A3 {
  std::set<int> s;
  std::unique_ptr<A2> u;
};
struct A4 {
  A3 a;
};
struct A5 {
  std::vector<A4> v;
};
struct A6 {
  A5 a;
};
struct A7 {
  A6 a;
};
struct A8 {
  A7 a;
};
int main() {
  A8 a;
  return (int)a.a.a.a.v.size();
}
