// expect: 'Bag' is __unsafe but its base 'std::vector<std::string_view>' is not; a conversion to 'std::vector<std::string_view>' would drop what the object borrows, and the base's public members would reach state the class's unchecked code relies on [SCX0200]
// An __unsafe class may not derive from a std type: its members would give
// the object borrows the checker never sees (push_back of a view).
#include <string>
#include <string_view>
#include <vector>
class __unsafe Bag : public std::vector<std::string_view> {};
int main() {
  Bag b;
  {
    std::string s(50, 'x');
    b.push_back(s);
  }
  return b[0][10];
}
