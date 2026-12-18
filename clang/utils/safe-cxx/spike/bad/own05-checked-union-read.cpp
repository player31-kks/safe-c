// expect: 'v_' is the raw storage of a [[gsl::Owner]] class, used in checked code; what is live in it is the class's own invariant, and a checked copy of the pointer could be freed twice [SCX0203]
// A checked method reads an owner's inline storage, which may hold no live element.
#include <cstddef>
#include <new>
// A fixed-capacity container of our own: inline storage in an anonymous
// union that only its '__unsafe' methods touch.
template <class T, std::size_t N> class [[gsl::Owner(T)]] fixed_vec {
  union {
    T e_[N];
  };
  std::size_t n_ = 0;
public:
  fixed_vec() {}
  fixed_vec(const fixed_vec &) = delete;
  fixed_vec &operator=(const fixed_vec &) = delete;
  __unsafe ~fixed_vec() {
    while (n_)
      e_[--n_].~T();
  }
  __unsafe void push_back(const T &x) {
    if (n_ == N)
      __builtin_trap();
    new (&e_[n_]) T(x);
    ++n_;
  }
  __unsafe T &operator[](std::size_t i) [[clang::lifetimebound]] {
    if (i >= n_)
      __builtin_trap();
    return e_[i];
  }
  std::size_t size() const { return n_; }
};
template <class T> struct [[gsl::Owner(T)]] one {
  union {
    T v_;
  };
  bool live_ = false;
  one() {}
  T first() const { return v_; }
};
int f() {
  one<int> o;
  return o.first();
}
