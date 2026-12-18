// expect: 'Bag' has a raw pointer field and its own destructor but no move constructor, move assignment; the compiler's copy copies the pointer, and both destructors free it [SCX0015]
// Hostile initializer_list or smart pointer conversion angle (round 3 follow-up).
#include <string>
#include <vector>
#include <optional>
#include <memory>
#include <functional>
#include <variant>
#include <any>
#include <tuple>
#include <utility>
#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <cstdio>
// Honest trusted view of a string's buffer: valid while the string is not changed or destroyed.
class __unsafe Span {
  const char* p_; size_t n_ = 0;
public:
  __unsafe Span() : p_(""), n_(0) {}
  __unsafe Span(const std::string& s) : p_(s.data()), n_(s.size()) {}
  __unsafe char at(size_t i) const { return i < n_ ? p_[i] : 0; }
  __unsafe size_t size() const { return n_; }
  __unsafe void reset(const std::string& s) { p_ = s.data(); n_ = s.size(); }
  __unsafe const char& operator[](size_t i) const { return i < n_ ? p_[i] : p_[0]; }
  __unsafe bool operator<(const Span& o) const { return n_ < o.n_; }
  __unsafe bool operator==(const Span& o) const { return n_ == o.n_; }
};
inline std::string L(char c = 'x') { return std::string(40, c); }
inline void use(const Span& s) { printf("%d\n", s.at(0)); }
// Honest owning int buffer. appendAll assumes o is not *this, which T13 lets it assume.
class __unsafe Bag {
  int* d_ = nullptr; size_t n_ = 0, cap_ = 0;
  __unsafe void grow() { size_t c = cap_ ? cap_ * 2 : 1; int* nd = new int[c]; for (size_t i = 0; i < n_; ++i) nd[i] = d_[i]; delete[] d_; d_ = nd; cap_ = c; }
public:
  Bag() = default;
  __unsafe Bag(const Bag& o) { for (size_t i = 0; i < o.n_; ++i) push(o.d_[i]); }
  __unsafe Bag& operator=(const Bag& o) { if (this != &o) { n_ = 0; for (size_t i = 0; i < o.n_; ++i) push(o.d_[i]); } return *this; }
  __unsafe ~Bag() { delete[] d_; }
  __unsafe void push(int x) { if (n_ == cap_) grow(); d_[n_++] = x; }
  __unsafe void appendAll(const Bag& o) { const int* src = o.d_; size_t m = o.n_; for (size_t i = 0; i < m; ++i) push(src[i]); }
  __unsafe int at(size_t i) const { return i < n_ ? d_[i] : 0; }
};
inline Bag B3() { Bag b; b.push(1); b.push(2); b.push(3); return b; }
// Honest view of a braced list's backing array (T9: a braced list lends a temporary).
class __unsafe IL {
  const int* p_ = nullptr; size_t n_ = 0;
public:
  IL() = default;
  __unsafe IL(std::initializer_list<int> l) : p_(l.begin()), n_(l.size()) {}
  __unsafe int at(size_t i) const { return i < n_ ? p_[i] : -1; }
};
#include <string_view>
#include <span>
// Honest views over a string_view / span argument's target.
class __unsafe SV {
  const char* p_ = ""; size_t n_ = 0;
public:
  SV() = default;
  __unsafe SV(std::string_view s) : p_(s.data()), n_(s.size()) {}
  __unsafe char at(size_t i) const { return i < n_ ? p_[i] : 0; }
};
class __unsafe SI {
  const int* p_ = nullptr; size_t n_ = 0;
public:
  SI() = default;
  __unsafe SI(std::span<const int> s) : p_(s.data()), n_(s.size()) {}
  __unsafe int at(size_t i) const { return i < n_ ? p_[i] : -1; }
};
// Honest view of one int argument.
class __unsafe IR {
  const int* p_ = nullptr;
public:
  __unsafe IR(const int& x) : p_(&x) {}
  __unsafe int get() const { return *p_; }
};
class __unsafe VB { public: virtual ~VB() = default; virtual char get() const { return 0; } };
class __unsafe VDs : public VB { const char* p_; public: __unsafe VDs(const std::string& s) : p_(s.data()) {} __unsafe char get() const override { return p_[0]; } };
int main() { std::unique_ptr<VB> u; { std::string s = L(); auto d = std::make_unique<VDs>(s); u = std::move(d); } printf("%d\n", u->get()); }
