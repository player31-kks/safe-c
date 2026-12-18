// [[clang::lifetime_capture_by(out)]] on a parameter is Rust's `'s: 'out`:
// a non-const reference to a container of views (or to a view) may be a
// parameter when another parameter names it. The body may store there only
// borrows of the parameters that name it (or statics), and callers take it
// to borrow those arguments, as with any borrow.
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
  constexpr basic_string_view(const C *s) : p_(s) {}
  basic_string_view(const basic_string<C, T> &s [[clang::lifetimebound]]);
  constexpr size_t size() const { return n_; }
};
template <class C, class T> class [[gsl::Owner]] basic_string {
  C buf_[16] = {};

public:
  basic_string() = default;
  basic_string(const C *) {}
  basic_string(const basic_string &) {}
  basic_string &operator=(const C *);
  void clear();
  ~basic_string() {}
};
using string = basic_string<char>;
using string_view = basic_string_view<char>;
template <class T> class [[gsl::Owner]] vector {
  T *p_ = nullptr;

public:
  vector();
  vector(const vector &);
  vector &operator=(const vector &);
  ~vector();
  T &operator[](size_t i);
  bool empty() const;
  size_t size() const;
  void push_back(const T &);
  template <class... A> T &emplace_back(A &&...);
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

// Accepted: the pattern itself, and a two-level call.
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
void push_twice(std::vector<std::string_view> &out,
                std::string_view s [[clang::lifetime_capture_by(out)]]) {
  push(out, s);
  push(out, "literal");
}
int ok() {
  std::string a = "x";
  std::vector<std::string_view> v;
  push(v, a);
  push_twice(v, a);
  return (int)v[0].size();
}

// Accepted: emplace_back, element assignment, a view target.
void put(std::vector<std::string_view> &out,
         const std::string &s [[clang::lifetime_capture_by(out)]]) {
  out.emplace_back(s);
  if (!out.empty())
    out[0] = s;
}
void set(std::string_view &out,
         std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out = s;
}

// Accepted: callers follow only the marked argument.
void push_one(std::vector<std::string_view> &out,
              std::string_view s [[clang::lifetime_capture_by(out)]],
              const std::string &unrelated) {
  out.push_back(s);
}
int narrow(const std::string &keep) {
  std::vector<std::string_view> v;
  {
    std::string tmp = "y";
    push_one(v, keep, tmp);
  }
  return (int)v[0].size();
}

// Refused: storing a parameter not marked for out.
void unmarked(std::vector<std::string_view> &out,
              std::string_view s [[clang::lifetime_capture_by(out)]],
              std::string_view u) { // expected-error {{this stores in a [[clang::lifetime_capture_by]] target a borrow of something no parameter}}
  out.push_back(u);
}

// Refused: storing a local's borrow.
void local(std::vector<std::string_view> &out,
           std::string_view s [[clang::lifetime_capture_by(out)]]) {
  std::string l = "z";
  out.push_back(l); // expected-error {{local variable 'l' does not live long enough}}
} // expected-note {{destroyed here}} expected-note {{later used here}}

// Refused: v used after the source string dies.
int dies() {
  std::vector<std::string_view> v;
  {
    std::string a = "x";
    push(v, a); // expected-error {{local variable 'a' does not live long enough}}
  } // expected-note {{destroyed here}}
  return (int)v[0].size(); // expected-note {{later used here}}
}

// Refused: v read after the source is cleared or reassigned.
int cleared() {
  std::string a = "x";
  std::vector<std::string_view> v;
  push(v, a); // expected-error {{'v' points into 'a', which a later call may move or free before 'v' is used}}
  a.clear(); // expected-note {{this call may move or free what 'a' holds}}
  return (int)v[0].size(); // expected-note {{'v' is used here}}
}
int reassigned() {
  std::string a = "x";
  std::vector<std::string_view> v;
  push(v, a); // expected-error {{'v' points into 'a', which a later call may move or free before 'v' is used}}
  a = "q"; // expected-note {{this call may move or free what 'a' holds}}
  return (int)v[0].size(); // expected-note {{'v' is used here}}
}

// Refused: v escapes into a longer-lived container.
int escapes() {
  std::vector<std::string_view> longer;
  {
    std::string a = "x";
    std::vector<std::string_view> v;
    push(v, a); // expected-error {{local variable 'a' does not live long enough}}
    push(longer, v[0]);
  } // expected-note {{destroyed here}}
  return (int)longer[0].size(); // expected-note {{later used here}}
}

// Refused: the marked argument is a temporary.
int temporary() {
  std::vector<std::string_view> v;
  push(v, std::string("t")); // expected-error {{temporary object does not live long enough}} expected-note {{destroyed here}} expected-warning {{object whose reference is captured by 'v' will be destroyed at the end of the full-expression}}
  return (int)v[0].size(); // expected-note {{later used here}}
}

// Refused: the attribute names a parameter taken by value.
void by_value(std::vector<std::string_view> out, // expected-error {{a [[clang::lifetime_capture_by]] target that is a parameter taken by value is not}}
              std::string_view s [[clang::lifetime_capture_by(out)]]) {}

// Refused: without the attribute, the parameter rule stays.
void no_mark(std::vector<std::string_view> &out, // expected-error {{parameter 'out' lets the function re-point the caller's reference, pointer, view or}}
             std::string_view s) {}

// Refused: the argument overlaps the container.
void push_ref(std::vector<std::string_view> &out,
              const std::string_view &s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int overlap() {
  std::vector<std::string_view> v;
  v.push_back("a");
  push_ref(v, v[0]); // expected-error {{the result of 'v[0]' points into 'v'}} expected-note {{this call may move or free what}} expected-note {{is used here}}
  return 0;
}

// lifetime_capture_by_this keeps working: the object borrows the argument.
struct str_refs {
  str_refs();
  void add(std::string_view s [[clang::lifetime_capture_by_this]]);
  int count() const;
};
int keep_this(const std::string &keep) {
  str_refs r;
  r.add(keep);
  return r.count();
}
int this_dies() {
  str_refs r;
  {
    std::string a = "x";
    r.add(a); // expected-error {{local variable 'a' does not live long enough}}
  } // expected-note {{destroyed here}}
  return r.count(); // expected-note {{later used here}}
}

// Safe C++ fix notes.
// expected-note@51 {{mark the parameter it comes from [[clang::lifetime_capture_by(target)]]}}
// expected-note@51 {{or store a copy}}
// expected-note@112 {{return the new view or iterator instead}}
// expected-note@112 {{or mark the parameters it stores [[clang::lifetime_capture_by(out)]]}}

// Safe C++ fix notes.
// expected-note@108 {{take it by non-const reference}}
