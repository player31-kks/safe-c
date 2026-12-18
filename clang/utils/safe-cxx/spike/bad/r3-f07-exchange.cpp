// expect: 'sv' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <string>
#include <string_view>
#include <utility>
int main() {
  std::string_view sv = "lit";
  std::string a(100, 'x');
  std::string_view old = std::exchange(sv, std::string_view(a));
  a = "y";
  a.shrink_to_fit();
  return sv[0];
}
