// expect: an iterator range that is not X.begin(), X.end()
#include <map>
#include <type_traits>

using respell_b1 = std::map<int, int>; struct respell_d1 : respell_b1 { using respell_b1::respell_b1; template <class U> requires std::is_same_v<std::remove_cvref_t<U>, respell_b1> respell_d1(U&& u) : respell_b1(static_cast<U&&>(u)) {} respell_d1() = default; };
int main() {
  std::map<int, int> m{{1, 2}, {3, 4}};
  respell_d1 n(m.end(), m.begin());
  return n.size();
}
