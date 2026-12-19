// Functions whose bounds Safe C++ proves (proven_*), and ones it does not
// (control_*, not marked). measure.sh compiles this at -O2 against the SDK's
// libc++ (hardening FAST, set by -fsafe-cxx) and counts the hardening traps
// left in each: none in a proven_ function, at least one in a control_.
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using std::size_t;

__bounds_proven unsigned proven_index_loop(const std::vector<unsigned> &v) {
  unsigned s = 0;
  for (size_t i = 0; i < v.size(); ++i)
    s += v[i];
  return s;
}
__bounds_proven unsigned proven_signed_loop(const std::vector<unsigned> &v) {
  unsigned s = 0;
  for (int i = 0; i < v.size(); ++i)
    s += v[i];
  return s;
}
__bounds_proven unsigned proven_range_for_span(std::span<const unsigned> s) {
  unsigned t = 0;
  for (unsigned x : s)
    t += x;
  return t;
}
__bounds_proven unsigned
proven_range_for_vector_as_span(const std::vector<unsigned> &v) {
  unsigned t = 0;
  for (unsigned x : std::span<const unsigned>(v))
    t += x;
  return t;
}
__bounds_proven unsigned proven_neighbors(std::span<const unsigned> s) {
  unsigned t = 0;
  for (size_t i = 0; i + 1 < s.size(); ++i)
    t += s[i] ^ s[i + 1];
  return t;
}
__bounds_proven unsigned
proven_array_constant(const std::array<unsigned, 4> &a) {
  return a[0] + a[3] + a.front() + a.back();
}
__bounds_proven unsigned proven_array_loop(const std::array<unsigned, 8> &a) {
  unsigned s = 0;
  for (size_t i = 0; i < a.size(); ++i)
    s += a[i];
  return s;
}
__bounds_proven unsigned proven_subspan(std::span<const unsigned> s) {
  if (s.size() < 4)
    return 0;
  std::span<const unsigned> t = s.subspan(1, 3);
  return t[0] + t[2] + s.first(2)[1] + s.last(1)[0];
}
__bounds_proven unsigned proven_front_back(const std::vector<unsigned> &v) {
  if (v.empty())
    return 0;
  return v.front() + v.back();
}
__bounds_proven unsigned proven_last_by_size(const std::vector<unsigned> &v) {
  if (v.size() < 1)
    return 0;
  return v[v.size() - 1];
}
__bounds_proven unsigned proven_init_list() {
  std::vector<unsigned> v{1, 2, 3};
  return v[2] + v.front() + v.back();
}
__bounds_proven unsigned proven_string_as_view(const std::string &s) {
  std::string_view v = s;
  if (v.size() < 2)
    return 0;
  return (unsigned char)v[1] + (unsigned char)v.front();
}
__bounds_proven unsigned proven_span_reassigned(std::span<const unsigned> s) {
  if (s.size() < 3)
    return 0;
  s = s.subspan(1);
  return s[1] + s.first<2>()[1];
}
__bounds_proven unsigned proven_checked_param(const std::vector<unsigned> &v,
                                              size_t i) {
  if (i >= v.size())
    return 0;
  return v[i];
}
__bounds_proven unsigned proven_string_loop(const std::string &s) {
  unsigned t = 0;
  for (size_t i = 0; i < s.size(); ++i)
    t += (unsigned char)s[i];
  return t;
}
__bounds_proven unsigned proven_view(std::string_view s) {
  if (s.size() < 3)
    return 0;
  s.remove_prefix(1);
  return (unsigned char)s[1];
}
static const unsigned table[4] = {1, 2, 3, 4};
__bounds_proven unsigned proven_table(unsigned i) {
  if (i >= 4)
    return 0;
  return table[i];
}

// Not provable: the same shapes without the check.
unsigned control_index_from_data(const std::vector<unsigned> &v,
                                 const std::vector<size_t> &idx) {
  if (idx.empty())
    return 0;
  return v[idx[0]];
}
unsigned control_unchecked_param(const std::vector<unsigned> &v, size_t i) {
  return v[i];
}
unsigned control_off_by_one(const std::vector<unsigned> &v) {
  unsigned s = 0;
  for (size_t i = 0; i <= v.size(); ++i)
    s += v[i];
  return s;
}
// Refused under __bounds_proven: the optimizer reloads the vector after
// push_back, and does not relate size() with empty().
unsigned control_after_push(std::vector<unsigned> &v, size_t i) {
  if (i >= v.size())
    return 0;
  v.push_back(1);
  return v[i];
}
unsigned control_size_then_back(const std::vector<unsigned> &v) {
  if (v.size() == 0)
    return 0;
  return v.back();
}
unsigned control_empty_then_index(const std::vector<unsigned> &v) {
  if (v.empty())
    return 0;
  return v[v.size() - 1];
}
// Refused under __bounds_proven: a vector's iterator checks against its
// capacity, and the loop compares with its end.
unsigned control_range_for_vector(const std::vector<unsigned> &v) {
  unsigned t = 0;
  for (unsigned x : v)
    t += x;
  return t;
}

#ifdef SELFTEST
// The gate's own test: a proven_ name on a function that is not provable
// (and not marked, so it compiles) must make measure.sh fail.
unsigned proven_selftest_unchecked(const std::vector<unsigned> &v, size_t i) {
  return v[i];
}
#endif
