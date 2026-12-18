// expect: field 'b' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <memory>
#include <optional>
#include <string>
#include <vector>
enum class E : unsigned char { A, B };
enum F { X, Y };
struct S {
  bool b;
  F f;
  int i;
};
struct T {
  bool b;
  T() {}
};
int main() {
  std::vector<T> v(3);
  return v[1].b ? 1 : 2;
}
