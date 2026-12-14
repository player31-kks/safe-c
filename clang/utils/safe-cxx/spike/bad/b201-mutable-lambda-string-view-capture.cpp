// expect: a mutable callable holding a view or iterator handed to a library function
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<std::string> v(3, std::string(100, 'x'));
  int sum = 0;
  std::string_view keep;
  std::for_each(v.begin(), v.end(), [keep, &sum](std::string& s) mutable {
    if (!keep.empty()) sum += keep[50];
    keep = s;
    s.clear(); s.shrink_to_fit();
  });
  return sum;
}
