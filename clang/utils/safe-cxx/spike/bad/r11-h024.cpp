// expect: field 'a' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <string>
#include <string_view>
struct P {
  int a;
  std::string s;
};
int dirty() {
  P p{1, std::string(100, 'x')};
  return p.s[1];
}
int use() {
  P p{p.a, p.s};
  return p.s.size();
}
int main() {
  int a = 0;
  for (int i = 0; i < 40000; ++i)
    a += dirty();
  return use() + (a & 1);
}
