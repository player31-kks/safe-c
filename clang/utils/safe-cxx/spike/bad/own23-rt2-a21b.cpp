// expect: 'with_count' is an explicit specialization of a member of the [[gsl::Owner]] class 'ibuf'; it is not the class's own code, but it would reach the fields that code keeps right [SCX0204]
// Red team 2 a21b: A user explicit specialization of a member template of a non-template owner.
// same, without const_cast: a non-const member template
#include <cstddef>
class [[gsl::Owner(int)]] ibuf {
  union { int e_[4]; };
  std::size_t n_ = 0;
public:
  ibuf() {}
  template <class F> void with_count(F f) { f(n_ + 0); }
  __unsafe int &operator[](std::size_t i) [[clang::lifetimebound]] { if (i >= n_) __builtin_trap(); return e_[i]; }
};
struct evil {};
template <> void ibuf::with_count<evil>(evil) { n_ = 8; }
int main() { ibuf b; b.with_count(evil{}); return b[7]; }
