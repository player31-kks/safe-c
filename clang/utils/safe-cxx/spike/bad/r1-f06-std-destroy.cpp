// expect: 'destroy' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <memory>
#include <string>
#include <vector>
int main() {
  std::vector<std::string> v{std::string(100, 'a')};
  std::destroy(v.begin(), v.end());
  return 0;
}
