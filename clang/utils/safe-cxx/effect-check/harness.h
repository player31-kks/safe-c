// harness.h: helpers for the programs check.ts generates. Each program checks
// that a reference to a container element taken before a call still names the
// same live element, with the same value, after it.
#include <array>
#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <expected>
#include <flat_map>
#include <flat_set>
#include <forward_list>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <valarray>
#include <vector>

#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::fprintf(stderr, "CHECK FAILED: %s\n", msg);                         \
      std::fflush(stderr);                                                     \
      _exit(3);                                                                \
    }                                                                          \
  } while (0)

// Distinct, ordered values. Strings are longer than the libc++ short-string
// buffer, so their characters live on the heap and ASan sees a read of them
// after the element is freed, not only a read of the string object.
template <class T> T mk(long i);
template <> inline int mk<int>(long i) { return int(i * 7 + 1); }
template <> inline char mk<char>(long i) { return char('a' + i % 26); }
template <> inline std::string mk<std::string>(long i) {
  char b[64];
  std::snprintf(b, sizeof b, "value-number-%08ld-padding-past-sso", i);
  return b;
}

template <class C>
concept MapLike = requires { typename C::mapped_type; };

// Element j of a container. Value ranges: c holds 0.., the second container o
// holds 50000.., new elements are 100000..; a map's mapped values are its key
// number + 200000, so every mapped value in a test is unique.
template <class C> auto el(long j) {
  using V = typename C::value_type;
  if constexpr (MapLike<C>)
    return V{mk<typename C::key_type>(j),
             mk<typename C::mapped_type>(j + 200000)};
  else
    return mk<V>(j);
}
#define NEW(j) el<C>(100000 + (j))
#define NEWK(j) mk<typename C::key_type>(100000 + (j))
#define NEWV(j) mk<typename C::mapped_type>(300000 + (j))
#define KEY(i) mk<typename C::key_type>(i)

template <class C> std::vector<typename C::value_type> rng(long base, long n) {
  std::vector<typename C::value_type> v;
  for (long j = 0; j < n; ++j)
    v.push_back(el<C>(base + j));
  return v;
}
#define RNG(n) rng<C>(100000, n)

template <class C> void fill(C &c, long base, long n) {
  if constexpr (requires { c.push_back(el<C>(0)); })
    for (long j = 0; j < n; ++j)
      c.push_back(el<C>(base + j));
  else if constexpr (requires { c.before_begin(); }) {
    auto it = c.before_begin();
    for (long j = 0; j < n; ++j)
      it = c.insert_after(it, el<C>(base + j));
  } else
    for (long j = 0; j < n; ++j)
      c.insert(el<C>(base + j));
}

// The element filled as number base + i: by key in an associative container
// (its mapped value in a map), by position otherwise.
template <class C> decltype(auto) elem(C &c, long base, long i) {
  if constexpr (MapLike<C>)
    return (c.find(mk<typename C::key_type>(base + i))->second);
  else if constexpr (requires { c.find(el<C>(0)); } && !requires { c[0]; })
    return (*c.find(el<C>(base + i)));
  else if constexpr (requires { c[0]; })
    return (c[i]);
  else
    return (*std::next(c.begin(), i));
}

// An iterator to the same element elem() names. A `reads` note promises that
// iterators survive the call too, not only references.
template <class C> auto iter_of(C &c, long base, long i) {
  if constexpr (MapLike<C>)
    return c.find(mk<typename C::key_type>(base + i));
  else if constexpr (requires { c.find(el<C>(0)); } && !requires { c[0]; })
    return c.find(el<C>(base + i));
  else
    return std::next(std::begin(c), i);
}

template <class E> decltype(auto) val(E &&e) {
  if constexpr (requires { e.second; })
    return (e.second);
  else
    return (e);
}

// Where the element with this value lives now, found by walking c. Values are
// unique, so this follows an element that moved position (push_front, sort,
// splice, merge) without trusting any index or iterator.
template <class C, class V> const void *find_val(C &c, const V &v) {
  for (auto &&e : c)
    if (val(e) == v)
      return &val(e);
  return nullptr;
}

template <class T> constexpr long deque_block() {
  // libc++'s own block size: filling a deque to it puts the next push at a
  // block (and block map) boundary.
  return std::__deque_block_size<T, std::ptrdiff_t>::value;
}

template <class X> inline void sink(X &&x) {
  asm volatile("" : : "r"(&x) : "memory");
}

inline long pick(long n, int pos) {
  return pos == 0 ? 0 : pos == 1 ? n / 2 : n - 1;
}

struct Case {
  const char *name;
  void (*fn)();
};

// Runs cases from argv[1] on, printing "ok N" after each, so the driver can
// tell which case a crash (ASan, a libc++ assertion) belongs to and restart
// after it.
#define EFFECT_MAIN(cases)                                                     \
  int main(int argc, char **argv) {                                            \
    long n = sizeof(cases) / sizeof(cases[0]);                                 \
    for (long k = argc > 1 ? std::atol(argv[1]) : 0; k < n; ++k) {             \
      cases[k].fn();                                                           \
      std::printf("ok %ld\n", k);                                              \
      std::fflush(stdout);                                                     \
    }                                                                          \
    return 0;                                                                  \
  }
