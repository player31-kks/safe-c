// expect: field 'views' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives [SCX0014]
// A view four containers down is still found (#174).
#include <map>
#include <string>
#include <string_view>
#include <vector>

struct BadNestedView {
  std::map<std::string, std::vector<std::vector<std::string_view>>> views;
};

int main() {
  BadNestedView b;
  return static_cast<int>(b.views.size());
}
