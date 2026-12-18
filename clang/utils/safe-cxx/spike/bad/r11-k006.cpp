// expect: reading a member before it is built is not allowed; until then it is uninitialized memory [SCX0156]
#include <string>
struct B {
  std::string c;
  B(const std::string &x) : c(x) {}
};
struct D : B {
  std::string s;
  D() : B(s), s("hi") {}
};
struct Junk {
  std::string a;
  std::string b;
};
int dirty() {
  Junk j{std::string(100, 'a'), std::string(100, 'b')};
  return j.b[1];
}
int use() {
  D d;
  return d.c.size();
}
int main() {
  int a = 0;
  for (int i = 0; i < 40000; ++i)
    a += dirty();
  return use() + (a & 1);
}
