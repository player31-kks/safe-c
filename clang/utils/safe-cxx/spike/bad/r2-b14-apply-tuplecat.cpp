// expect: 'apply' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <tuple>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  return std::apply(
      [](std::vector<int> &a, std::vector<int> &b) {
        const int &r = b[0];
        a.clear();
        a.shrink_to_fit();
        return r;
      },
      std::tuple_cat(std::forward_as_tuple(v), std::forward_as_tuple(v)));
}
