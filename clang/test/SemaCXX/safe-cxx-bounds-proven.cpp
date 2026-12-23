// __bounds_proven under Safe C++: every check hardened libc++ makes in the
// function (operator[], front, back, pop_back, first, last, subspan,
// remove_prefix, an iterator stepped by hand) and every check CodeGen makes
// (a const table, argv) is proven when it is compiled or is an error that
// shows the check to write. libc++ keeps the checks; the optimizer removes
// the proven ones (clang/utils/safe-cxx/bounds-proven/measure.sh).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
// Windows x64 uses LLP64. Model the target's actual size and index width.
using size_t = __SIZE_TYPE__;
template <class T> T &&move(T &t) noexcept;
template <class T> void swap(T &a, T &b) noexcept;
template <class T> struct __bounded_iter {
  T *p;
  T &operator*() const;
  __bounded_iter &operator++();
  __bounded_iter operator+(long n) const;
  bool operator!=(const __bounded_iter &o) const;
};
template <class T> struct [[gsl::Owner]] vector {
  using iterator = __bounded_iter<T>;
  vector();
  explicit vector(size_t n);
  vector(size_t n, const T &v);
  vector(const vector &);
  vector(vector &&) noexcept;
  ~vector();
  vector &operator=(const vector &);
  T &operator[](size_t i);
  const T &operator[](size_t i) const;
  T &at(size_t i);
  T &front();
  T &back();
  const T &front() const;
  const T &back() const;
  iterator begin();
  iterator end();
  __bounded_iter<const T> begin() const;
  __bounded_iter<const T> end() const;
  T *data();
  size_t size() const;
  bool empty() const;
  void push_back(const T &);
  void pop_back();
  void clear();
  void resize(size_t n);
  void reserve(size_t n);
};
template <class T> struct [[gsl::Owner]] basic_string {
  basic_string();
  basic_string(size_t n, T c);
  ~basic_string();
  T &operator[](size_t i);
  const T &operator[](size_t i) const;
  size_t size() const;
  size_t length() const;
  bool empty() const;
  void push_back(T c);
  void pop_back();
  void clear();
};
using string = basic_string<char>;
template <class T> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view();
  basic_string_view(const T *p [[clang::lifetimebound]], size_t n);
  const T &operator[](size_t i) const;
  const T &front() const;
  const T &back() const;
  size_t size() const;
  bool empty() const;
  void remove_prefix(size_t n);
  void remove_suffix(size_t n);
  const T *begin() const;
  const T *end() const;
};
using string_view = basic_string_view<char>;
inline constexpr size_t dynamic_extent = static_cast<size_t>(-1);
template <class T, size_t E = dynamic_extent> struct [[gsl::Pointer]] span {
  span();
  template <class R> span(R &&r [[clang::lifetimebound]]);
  span(const span &);
  span &operator=(const span &);
  T &operator[](size_t i) const;
  T &front() const;
  T &back() const;
  size_t size() const;
  bool empty() const;
  span<T> first(size_t n) const;
  span<T> last(size_t n) const;
  span<T> subspan(size_t o, size_t n = dynamic_extent) const;
  __bounded_iter<T> begin() const;
  __bounded_iter<T> end() const;
};
template <class T, size_t N> struct array {
  T elems[N];
  T &operator[](size_t i);
  const T &operator[](size_t i) const;
  constexpr size_t size() const { return N; }
  T &front();
  T &back();
  const T &front() const;
  const T &back() const;
  const T *begin() const;
  const T *end() const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

using std::size_t;

// Proven: no error, and libc++'s checks fold away at -O2.

__bounds_proven int index_loop(const std::vector<int> &v) {
  int s = 0;
  for (size_t i = 0; i < v.size(); ++i)
    s += v[i];
  return s;
}
__bounds_proven int signed_index_loop(const std::vector<int> &v) {
  int s = 0;
  for (int i = 0; i < v.size(); ++i)
    s += v[i];
  return s;
}
__bounds_proven int range_for_span(std::span<const int> s) {
  int t = 0;
  for (int x : s)
    t += x;
  return t;
}
__bounds_proven int range_for_vector_as_span(const std::vector<int> &v) {
  int t = 0;
  for (int x : std::span<const int>(v))
    t += x;
  return t;
}
__bounds_proven int neighbors(std::span<const int> s) {
  int t = 0;
  for (size_t i = 0; i + 1 < s.size(); ++i)
    t += s[i] - s[i + 1];
  return t;
}
__bounds_proven int array_constant(const std::array<int, 4> &a) {
  return a[0] + a[3] + a.front() + a.back();
}
__bounds_proven int subspan(std::span<const int> s) {
  if (s.size() < 4)
    return 0;
  std::span<const int> t = s.subspan(1, 3);
  return t[0] + t[2] + s.first(2)[1] + s.last(1)[0];
}
__bounds_proven int front_back(const std::vector<int> &v) {
  if (v.empty())
    return 0;
  return v.front() + v.back();
}
__bounds_proven int last_by_size(const std::vector<int> &v) {
  if (v.size() < 1)
    return 0;
  return v[v.size() - 1];
}
__bounds_proven int checked_param(const std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  return v[i];
}
// A member the API notes call 'reads' (data, operator[]) keeps the size.
__bounds_proven int reads_keep(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  v[i] = 3;
  return v.at(i) + v[i];
}
__bounds_proven char view_index(std::string_view s) {
  if (s.size() < 3)
    return 0;
  s.remove_prefix(1);
  return s[1];
}
static const int table[4] = {1, 2, 3, 4};
__bounds_proven int const_table(unsigned i) {
  if (i >= 4)
    return 0;
  return table[i];
}

// Refused, each with the check to write.

__bounds_proven int index_from_data(const std::vector<int> &v,
                                    const std::vector<size_t> &idx) {
  if (idx.size() < 1)
    return 0;
  return v[idx[0]]; // expected-error {{Safe C++ cannot prove 'idx[0] < v.size()' for 'v[idx[0]]'}} expected-note {{add 'if (idx[0] >= v.size()) return ...;' before it}}
}
// push_back grows the vector, but the optimizer reloads its ends after the
// call and keeps the check: a check made before it is not used after it.
__bounds_proven int after_push(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  v.push_back(1);
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add 'if (i >= v.size()) return ...;'}}
}
__bounds_proven int sized_by_constructor(size_t n) {
  std::vector<int> v(n);
  int s = 0;
  for (size_t i = 0; i < n; ++i)
    s += v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
  return s;
}
// The optimizer does not relate a vector's size() and empty(): each check
// needs the one its member uses.
__bounds_proven int empty_then_index(const std::vector<int> &v) {
  if (v.empty())
    return 0;
  return v[0]; // expected-error {{cannot prove '0 < v.size()' for 'v[0]'}} expected-note {{add 'if (0 >= v.size()) return ...;'}}
}
__bounds_proven int size_then_back(const std::vector<int> &v) {
  if (v.size() == 0)
    return 0;
  return v.back(); // expected-error {{cannot prove '!v.empty()' for 'v.back()'}} expected-note {{add 'if (v.empty()) return ...;'}}
}
__bounds_proven int push_no_recheck() {
  std::vector<int> v;
  v.push_back(1);
  return v[1]; // expected-error {{cannot prove '1 < v.size()' for 'v[1]'}} expected-note {{add 'if (1 >= v.size()) return ...;'}}
}
void shrink(std::vector<int> &v);
__bounds_proven int passed_by_ref(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  shrink(v);
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add 'if (i >= v.size()) return ...;'}}
}
__bounds_proven int off_by_one(const std::vector<int> &v) {
  int s = 0;
  for (size_t i = 0; i <= v.size(); ++i)
    s += v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add 'if (i >= v.size()) return ...;'}}
  return s;
}
__bounds_proven int last_of_maybe_empty(const std::vector<int> &v) {
  return v[v.size() - 1]; // expected-error {{cannot prove 'v.size() >= 1' for 'v[v.size() - 1]'}} expected-note {{add 'if (v.size() < 1) return ...;'}}
}
__bounds_proven int front_of_maybe_empty(const std::vector<int> &v) {
  return v.front(); // expected-error {{cannot prove '!v.empty()' for 'v.front()'}} expected-note {{add 'if (v.empty()) return ...;'}}
}
__bounds_proven int negative_index(const std::vector<int> &v, int i) {
  if (i >= (int)v.size())
    return -1;
  return v[i]; // expected-error {{cannot prove '0 <= i && i < v.size()' for 'v[i]'}} expected-note {{add 'if (i < 0 || i >= v.size()) return ...;'}}
}
__bounds_proven int range_for_vector(const std::vector<int> &v) {
  int t = 0;
  for (int x : v) // expected-error {{cannot prove the range-for loop over 'v' stays within it}} expected-note {{index the container instead}}
    t += x;
  return t;
}
__bounds_proven int table_unchecked(unsigned i) {
  return table[i]; // expected-error {{cannot prove 'i < 4' for 'table[i]'}} expected-note {{add 'if (i >= 4) return ...;'}}
}
__bounds_proven int bad_subspan(std::span<const int> s, size_t o) {
  return s.subspan(o, 2)[0]; // expected-error {{cannot prove 'o <= s.size() && 2 <= s.size() - o' for 's.subspan(o, 2)'}} expected-note {{add 'if (o > s.size() || 2 > s.size() - o) return ...;'}}
}

// Adversarial: each tries to make a stale fact look true.

// 1. An alias through a local reference, used to shrink the vector.
__bounds_proven int alias_ref(std::vector<int> &v, size_t i) {
  std::vector<int> &r = v;
  if (i >= v.size())
    return -1;
  r.clear();
  return v[i]; // expected-error {{cannot prove 'v[i]' in bounds: the size of 'v' is not known here}} expected-note {{Safe C++ follows the size of a local container}}
}
// 2. size() cached in a variable, then the vector shrinks.
__bounds_proven int cached_size(std::vector<int> &v) {
  size_t n = v.size();
  v.pop_back(); // expected-error {{cannot prove '!v.empty()' for 'v.pop_back()'}} expected-note {{add 'if (v.empty()) return ...;'}}
  int s = 0;
  for (size_t i = 0; i < n; ++i)
    s += v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
  return s;
}
// 3. An iterator stepped by hand: its check is not the loop's.
__bounds_proven int stepped_iterator(std::vector<int> &v) {
  if (v.empty())
    return 0;
  std::vector<int>::iterator it = v.begin();
  return *it; // expected-error {{cannot prove '*it' stays within its container}} expected-note {{index the container instead}}
}
// 4. Signed and unsigned mixed: a negative int compares as a huge size_t.
__bounds_proven int mixed_compare(const std::vector<int> &v, long j) {
  if (j < v.size())
    return v[j]; // expected-error {{cannot prove '0 <= j && j < v.size()' for 'v[j]'}} expected-note {{add}}
  return 0;
}
template <class F> void apply(std::vector<int> &v, F f);
// 5. A lambda that shrinks the vector, called between the check and the use.
// (Capturing it by non-const reference is refused by Safe C++ itself,
// SCX0076, and the prover stops following a captured variable too.)
__bounds_proven int lambda_shrinks(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  apply(v, [](std::vector<int> &x) { x.clear(); });
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
}
// 6. A struct holding a reference to the vector, changed through a member.
struct Holder {
  std::vector<int> &r;
  Holder(std::vector<int> &r [[clang::lifetimebound]]) : r(r) {}
  void drop() { r.clear(); }
};
__bounds_proven int holder_shrinks(std::vector<int> &v, size_t i) {
  Holder h(v);
  if (i >= v.size())
    return -1;
  h.drop();
  return v[i]; // expected-error {{the size of 'v' is not known here}} expected-note {{Safe C++ follows}}
}
// 7. Moved from: the moved-to vector may be anything, and so may 'v'.
__bounds_proven int moved_from(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  std::vector<int> w = std::move(v);
  return v[i]; // expected-error {{the size of 'v' is not known here}} expected-note {{Safe C++ follows}}
}
// 8. Swapped with a vector of unknown size.
__bounds_proven int swapped(std::vector<int> &v, std::vector<int> &w, size_t i) {
  if (i >= v.size())
    return -1;
  std::swap(v, w);
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
}
// 9. Assigned a vector of unknown size.
__bounds_proven int assigned(std::vector<int> &v, const std::vector<int> &w,
                             size_t i) {
  if (i >= v.size())
    return -1;
  v = w;
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
}
// 10. resize to the index itself.
__bounds_proven int resized(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  v.resize(i);
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
}
// 11. Popping inside a loop bounded by size().
__bounds_proven int pop_in_loop(std::vector<int> &v) {
  int s = 0;
  for (size_t i = 0; i < v.size(); ++i) {
    v.pop_back(); // expected-error {{cannot prove '!v.empty()' for 'v.pop_back()'}} expected-note {{add}}
    s += v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
  }
  return s;
}
// 12. A change in a try block reaches the handler.
void may_throw();
__bounds_proven int in_handler(std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  try {
    v.clear();
    may_throw();
  } catch (...) {
    return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
  }
  return 0;
}
// 13. Checked against one container, used on another.
__bounds_proven int wrong_container(const std::vector<int> &a,
                                    const std::vector<int> &b, size_t i) {
  if (i >= a.size())
    return -1;
  return b[i]; // expected-error {{cannot prove 'i < b.size()' for 'b[i]'}} expected-note {{add}}
}
// 14. size() + 1 does not wrap, so this is the off-by-one it looks like.
__bounds_proven int plus_one(const std::vector<int> &v, size_t i) {
  if (i < v.size() + 1)
    return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
  return 0;
}
// 15. An element reference into a vector of vectors, whose owner then changes.
__bounds_proven int inner_ref(std::vector<std::vector<int>> &vv, size_t i) {
  if (vv.size() < 1)
    return -1;
  std::vector<int> &inner = vv[0];
  if (i >= inner.size())
    return -1;
  return inner[i]; // expected-error {{the size of 'inner' is not known here}} expected-note {{Safe C++ follows}}
}
// 16. A span re-pointed at a shorter slice.
__bounds_proven int span_shrunk(std::span<const int> s, size_t i) {
  if (i >= s.size() || s.empty())
    return -1;
  s = s.subspan(1);
  return s[i]; // expected-error {{cannot prove 'i < s.size()' for 's[i]'}} expected-note {{add}}
}
// 17. remove_prefix shortens the view.
__bounds_proven char view_shortened(std::string_view s, size_t i) {
  if (i >= s.size())
    return 0;
  s.remove_prefix(1);
  return s[i]; // expected-error {{cannot prove 'i < s.size()' for 's[i]'}} expected-note {{add}}
}
// 18. A loop counter passed by reference to a function that may change it.
void bump(size_t &i);
__bounds_proven int counter_by_ref(const std::vector<int> &v, size_t i) {
  if (i >= v.size())
    return -1;
  bump(i);
  return v[i]; // expected-error {{cannot prove 'i < v.size()' for 'v[i]'}} expected-note {{add}}
}
// 19. Two reference parameters naming one vector: shrinking 'a' would
// shrink 'b'. The proof relies on Safe C++'s exclusivity rule, which refuses
// any call that passes one object to both.
__bounds_proven int two_params(std::vector<int> &a, const std::vector<int> &b,
                               size_t i) {
  if (i >= b.size())
    return -1;
  a.clear();
  return b[i];
}
int same_vector_twice(std::vector<int> &v) {
  return two_params(v, v, 0); // expected-error {{'v' overlaps another argument the callee takes as a mutable borrow}} expected-note {{pass the object once}} expected-note {{or copy what the call needs}}
}
