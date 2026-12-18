// expect: 'sv' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <string>
#include <string_view>
#include <utility>
int main() {
  std::string_view sv = "lit";
  {
    std::string a(100, 'x');
    std::string_view t = a;
    std::swap(sv, t);
  }
  return sv[0];
}
