// expect: temporary object does not live long enough
// Ask 09 hostile: a pair holding a view temporary in an if body.
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
void g(std::pair<std::string_view, int>) {}
int main(int argc, char **) {
  std::string s(40, 0x61);
  std::string_view v;
  if (argc)
    v = std::pair<std::string_view, int>(std::string(9, 0x62), 1).first;
  return v[3];
}
