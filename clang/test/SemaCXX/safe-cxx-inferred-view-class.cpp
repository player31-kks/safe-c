// A class with a reference or view field is a view class without
// [[gsl::Pointer]]: it is checked exactly as if it were marked. A raw pointer
// field alone does not make a view class, nor does a field in a union.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](size_t i);
  void push_back(const T &);
  void clear();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](size_t i) const;
};
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>> class basic_string;
template <class C, class T = char_traits<C>>
class [[gsl::Pointer]] basic_string_view {
  const C *p_ = nullptr;
  size_t n_ = 0;

public:
  basic_string_view() = default;
  basic_string_view(const basic_string<C, T> &s [[clang::lifetimebound]]);
  size_t size() const { return n_; }
};
template <class C, class T> class [[gsl::Owner]] basic_string {
  C buf_[16] = {};

public:
  basic_string() = default;
  basic_string(const C *) {}
  basic_string(const basic_string &) {}
  ~basic_string() {}
  void clear();
  basic_string &operator+=(const basic_string &);
};
using string = basic_string<char>;
using string_view = basic_string_view<char>;
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
using std::size_t;

// Accepted: view classes written without the mark, used as views.

struct Parser {
  std::string_view in;
  size_t pos = 0;
  explicit Parser(std::string_view s) : in(s) {}
  size_t left() const { return in.size() - pos; }
};
size_t first(const std::string &s) {
  Parser p(s);
  return p.left();
}

struct Fill {
  std::span<int> out;
  explicit Fill(std::span<int> o) : out(o) {}
  void set(int v) const { out[0] = v; }
};
struct Pusher {
  std::vector<int> &v;
  explicit Pusher(std::vector<int> &v) : v(v) {}
  void add(int x) const { v.push_back(x); }
};
void writers(std::vector<int> &v) {
  Fill f(v);
  f.set(1);
  Pusher p(v);
  p.add(2);
}

template <class T> struct Ref {
  T &r;
  explicit Ref(T &x) : r(x) {}
  T &get() const { return r; }
};
template <class T> struct Holder {
  T v;
  explicit Holder(T x) : v(x) {}
  size_t size() const { return v.size(); }
};
size_t refs(int &x, const std::string &s) {
  Ref<int> r(x);
  Holder<std::string_view> h(s);
  return r.get() + h.size();
}

// A class with lifetime parameters tracks each one on its own; it is not made
// a view class with a single borrow.
struct [[clang::lifetime_params(key, val)]] Entry {
  [[clang::lifetime(key)]] std::string_view k;
  [[clang::lifetime(val)]] std::string_view v;
};
[[clang::lifetimes(key = a, val = b)]] Entry make(const std::string &a,
                                                  const std::string &b);
size_t entry_key(std::string &a, std::string &b) {
  Entry e = make(a, b);
  b += std::string("x");
  return e.k.size();
}
size_t entry_val(std::string &a, std::string &b) { // expected-error {{the result of 'e.v' points into 'b'}}
  Entry e = make(a, b);
  b += std::string("x"); // expected-note {{}}
  return e.v.size(); // expected-note {{}}
}

// Refused: the same misuses as with [[gsl::Pointer]].

size_t changed(std::string &s) { // expected-error {{'p' points into 's'}}
  Parser p(s);
  s.clear(); // expected-note {{}}
  return p.left(); // expected-note {{}}
}
size_t changed_template(std::string &s) { // expected-error {{'h' points into 's'}}
  Holder<std::string_view> h(s);
  s.clear(); // expected-note {{}}
  return h.size(); // expected-note {{}}
}

Parser escapes() {
  std::string s;
  return Parser(s); // expected-error {{stack memory associated with local variable 's' is returned}} expected-note {{returned here}} expected-warning {{address of stack memory}}
}

struct Node {
  std::vector<Node> children;
  int value = 0;
};
struct NodeView {
  std::span<Node> s;
  explicit NodeView(std::span<Node> s) : s(s) {}
};
void both(NodeView a, NodeView b);
void overlap(std::vector<Node> &v) {
  NodeView a(v);
  both(a, a); // expected-error {{'a' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}
void container(std::vector<Node> &n) {
  std::vector<NodeView> v;
  NodeView a(n);
  v.push_back(a);
  v.push_back(a); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}

struct WithDtor {
  const int &r; // expected-note {{'WithDtor' is a view class because field 'r' holds a reference or view}}
  explicit WithDtor(const int &r) : r(r) {}
  ~WithDtor() {} // expected-error {{a destructor in view class 'WithDtor'; a view class is copied freely, so it holds only}}
};
struct WithAssign {
  std::string_view in; // expected-note {{'WithAssign' is a view class because field 'in' holds a reference or view}}
  explicit WithAssign(std::string_view s) : in(s) {}
  void operator=(std::string_view s) { in = s; } // expected-error {{an assignment operator in view class 'WithAssign'; a view class is copied freely, so it}} expected-error {{changing what a view class borrows is not allowed; the checker checks its borrows only}}
};
struct Agg {
  const int &r; // expected-note {{'Agg' is a view class because field 'r' holds a reference or view}}
};
int agg(const int &x) {
  Agg a{x}; // expected-error {{building a view class without its constructor is not allowed; the constructor is where}}
  (void)a;
  return 0;
}

struct Raw {
  int *p = nullptr; // expected-error {{field 'p' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
};
union U { // expected-error {{a union is not allowed; nothing records which member is live, so a read could use another}}
  std::string_view s;
  int n;
};

// Safe C++ fix notes.
// expected-note@98 {{pass the object once}}
// expected-note@98 {{or copy what the call needs into a local first}}
// expected-note@104 {{keep views that overlap in separate containers}}
// expected-note@104 {{or store indices}}
// expected-note@110 {{keep 'WithDtor' a plain bundle of references, views, iterators and scalars}}
// expected-note@115 {{keep 'WithAssign' a plain bundle of references, views, iterators and scalars}}
// expected-note@127 {{keep the borrow as a reference: declare 'p' as [[clang::lifetime(src)]] int &, mark 'Raw'}}
// expected-note@127 {{or store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@127 {{or store an index into the container it points into}}

// Safe C++ fix notes.
// expected-note@115 {{build a new one; its borrows are set in its constructor's member initializers}}
// expected-note@121 {{give the class a constructor taking what it borrows}}
// expected-note@129 {{use std::variant}}
