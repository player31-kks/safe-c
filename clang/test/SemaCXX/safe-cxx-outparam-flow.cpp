// Out-parameters are another way to return. After a call, what each writable
// argument holds (through a non-const pointer or reference, a span of views,
// a non-const method's object) also borrows from the call's other arguments,
// unless [[clang::lifetime_capture_by]] on a body the checker does not see
// says where each one goes. A view of a local stored through an
// out-parameter is then refused where it is used after the local dies, and
// a callee may not store a borrow of its own local there.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>> class basic_string;
template <class C, class T = char_traits<C>>
class [[gsl::Pointer]] basic_string_view {
  const C *p_ = nullptr;
  size_t n_ = 0;

public:
  constexpr basic_string_view() = default;
  basic_string_view(const basic_string<C, T> &s [[clang::lifetimebound]]);
  constexpr size_t size() const { return n_; }
  constexpr void remove_prefix(size_t n) {
    p_ += n;
    n_ -= n;
  }
};
template <class C, class T> class [[gsl::Owner]] basic_string {
  C buf_[16] = {};

public:
  basic_string() = default;
  basic_string(const C *) {}
  basic_string(const basic_string &) {}
  ~basic_string() {}
};
using string = basic_string<char>;
using string_view = basic_string_view<char>;
template <class T> class [[gsl::Owner]] vector {
  T *p_ = nullptr;

public:
  vector();
  explicit vector(size_t n);
  ~vector();
  T &operator[](size_t i);
  T &front();
  void push_back(const T &);
};
template <class T> class [[gsl::Pointer]] span {
  T *p_ = nullptr;

public:
  span();
  span(vector<T> &v [[clang::lifetimebound]]);
  T &operator[](size_t i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

// Accepted: shrinking a view through a pointer moves and frees nothing.
bool skip(std::string_view *in) {
  in->remove_prefix(1);
  return true;
}

// Accepted: a trusted helper stores an empty view, which borrows nothing.
__unsafe static void set_match(std::string_view *m, std::string_view v) {
  *m = v;
}
bool clear(std::string_view *match) {
  set_match(match, std::string_view());
  return true;
}

// Accepted: a checked callee stores a parameter's view into another
// parameter; its caller follows it.
void keep(std::vector<std::string_view> *out, const std::string &s) {
  out->push_back(s);
}
unsigned long keep_twice(std::vector<std::string_view> *out,
                         const std::string &s) {
  keep(out, s);
  keep(out, s);
  return out->front().size();
}

// Accepted: lifetime_capture_by on a trusted declaration narrows the flow;
// tmp does not reach v.
__unsafe void put(std::span<std::string_view> out,
                  std::string_view v [[clang::lifetime_capture_by(out)]],
                  const std::string &unrelated);
unsigned long narrow(const std::string &keep) {
  std::vector<std::string_view> v(1);
  {
    std::string tmp = "x";
    put(v, keep, tmp);
  }
  return v[0].size();
}

// Refused: the narrowed flow is still followed.
unsigned long narrow_bad(const std::string &keep) {
  std::vector<std::string_view> v(1);
  {
    std::string tmp = "x";
    put(v, tmp, keep); // expected-error {{local variable 'tmp' does not live long enough}}
  } // expected-note {{destroyed here}}
  return v[0].size(); // expected-note {{later used here}}
}

// Refused: a checked callee, called directly.
unsigned long direct(std::vector<std::string_view> *out) {
  {
    std::string l = "x";
    keep(out, l); // expected-error {{local variable 'l' does not live long enough}}
  } // expected-note {{destroyed here}}
  return out->front().size(); // expected-note {{later used here}}
}

// Refused: a declaration only may store any argument's borrow into a span
// of views it is given.
void keep_decl(std::span<std::string_view> out, const std::string &s);
unsigned long decl_only() {
  std::vector<std::string_view> v(1);
  {
    std::string l = "x";
    keep_decl(v, l); // expected-error {{local variable 'l' does not live long enough}}
  } // expected-note {{destroyed here}}
  return v[0].size(); // expected-note {{later used here}}
}

// Refused: an __unsafe helper.
unsigned long unsafe_helper(std::string_view *m) {
  {
    std::string l = "x";
    set_match(m, l); // expected-error {{local variable 'l' does not live long enough}}
  } // expected-note {{destroyed here}}
  return m->size(); // expected-note {{later used here}}
}

// Refused: a member call on a container of views through a pointer.
unsigned long member(std::vector<std::string_view> *out) {
  {
    std::string l = "x";
    out->push_back(l); // expected-error {{local variable 'l' does not live long enough}}
  } // expected-note {{destroyed here}}
  return out->front().size(); // expected-note {{later used here}}
}

// Refused: push_back of a view into a vector taken by reference (a
// parameter type refused on its own), used by the caller after the local
// dies.
void add(std::vector<std::string_view> &v, // expected-error {{parameter 'v' lets the function re-point the caller's reference, pointer, view or}}
         const std::string &s) {
  v.push_back(s);
}
unsigned long by_ref() {
  std::vector<std::string_view> v;
  {
    std::string l = "x";
    add(v, l); // expected-error {{local variable 'l' does not live long enough}}
  } // expected-note {{destroyed here}}
  return v[0].size(); // expected-note {{later used here}}
}

// Refused: a callee may not store a borrow of its own local, through a
// pointer or a span, any more than it may return one.
void keep_local(std::vector<std::string_view> *out) {
  std::string l = "x";
  out->push_back(l); // expected-error {{local variable 'l' does not live long enough}}
} // expected-note {{destroyed here}} expected-note {{later used here}}

// Refused: a span variable is a second name for the elements, so the caller
// could not follow what the callee stores through it.
unsigned long span_var() {
  std::vector<std::string_view> v(1);
  std::span<std::string_view> s = v;
  std::string l = "x";
  keep_decl(s, l); // expected-error {{handing a span or iterator that can write views to a function, other than one made from a}}
  return v[0].size();
}

// Safe C++ fix notes.
// expected-note@96 {{return the new view or iterator instead}}
// expected-note@96 {{or mark the parameters it stores [[clang::lifetime_capture_by(v)]]}}

// Safe C++ fix notes.
// expected-note@122 {{pass the container's variable}}
// expected-note@122 {{or return the views}}
