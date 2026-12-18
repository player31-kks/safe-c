// expect: 'clear_count' is an explicit specialization of a member of the [[gsl::Owner]] class 'mv'; it is not the class's own code, but it would reach the fields that code keeps right [SCX0204]
// Red team 2 a05: A user explicit specialization of a plain member of a class template owner.
// explicit specialization of a checked non-template member of a class template
#include <cstddef>
template <class T> class [[gsl::Owner(T)]] mv {
  union { T e_[4]; };
  std::size_t n_ = 0;
public:
  mv() {}
  mv(const mv &) = delete;
  void clear_count() { n_ = 0; }  // checked, correct: leaks nothing for trivially destructible T
  __unsafe T &operator[](std::size_t i) [[clang::lifetimebound]] { if (i >= n_) __builtin_trap(); return e_[i]; }
};
template <> void mv<int>::clear_count() { n_ = 8; }
int main() { mv<int> v; v.clear_count(); return v[7]; }
