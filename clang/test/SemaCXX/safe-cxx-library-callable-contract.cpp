// The standard library calls a lambda, function or function object it is
// given with no checked call site, so such a callable is checked against one
// contract instead of a call site:
// - its reference and view parameters and the object it is called on may be
//   one object (nth_element compares an element with itself);
// - its result may not borrow from what it is given, since the library may
//   store it over that object (an in-place transform, accumulate), unless the
//   library hands the result back (a projection, std::visit);
// - a callable the library may change between calls keeps no borrow in its
//   own state, since the library may free what one call borrowed before the
//   next call.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  using value_type = T;
  vector();
  ~vector();
  T &operator[](unsigned long i);
  const T &operator[](unsigned long i) const;
  void clear();
  void push_back(const T &x);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  T &operator[](unsigned long i) const;
  unsigned long size() const;
};
template <class R, class F> F for_each(R &a, F f);
template <class R, class C> void sort(R &a, C c);
template <class R, class F> void transform(R &a, F f);
template <class R, class T, class F> T accumulate(const R &a, T init, F f);
template <class T>
const T &max(const T &a [[clang::lifetimebound]],
             const T &b [[clang::lifetimebound]]);
struct identity {};
namespace ranges {
template <class R, class C, class Proj = identity>
void sort(R &a, C c, Proj proj = {});
} // namespace ranges
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
struct Node {
  std::vector<Node> kids;
  int value = 0;
};
using CView = std::span<const Node>;

const Node &child(const Node &acc [[clang::lifetimebound]], const Node &x);
Node copyChild(const Node &n);

// A function object the library calls; its state persists between calls.
struct Counter {
  int n = 0;
  void operator()(const Node &x) { n += x.value; }
};

void refused(std::vector<Node> &v, Node init) {
  // The result is a reference into the argument the library assigns it to.
  (void)std::accumulate(v, init, [](const Node &acc, const Node &) -> const Node & { return acc.kids[0]; }); // expected-error {{a callable returning a reference or view handed to a library function is not allowed; the}}
  (void)std::accumulate(v, init, child); // expected-error {{a callable returning a reference or view handed to a library function is not allowed; the}}
  // State that keeps a borrow from one call to the next.
  // The callable may change the element it borrowed, or the borrow is of
  // a copy that dies with the call, or the algorithm moves the elements.
  std::for_each(v, [keep = CView()](Node &n) mutable { (void)n; }); // expected-error {{a mutable callable holding a view or iterator handed to a library function is not}}
  std::for_each(v, [keep = CView()](Node n) mutable { (void)n; }); // expected-error {{a mutable callable holding a view or iterator handed to a library function is not}}
  std::sort(v, [keep = CView()](const Node &a, const Node &b) mutable { return a.value < b.value; }); // expected-error {{a mutable callable holding a view or iterator handed to a library function is not}}
  // The two parameters may be one element: clearing one frees what the
  // other's reference points into.
  // A capture is no parameter: the call site keeps it apart from the range.
  std::for_each(v, [&v](const Node &x) { v.push_back(x); }); // expected-error {{overlaps}}
  std::sort(v, [](Node &a, const Node &b) { // expected-error {{points into 'a'}} expected-error {{points into 'b'}} expected-error {{std::sort may call the callable with the same element as both arguments, and the callable}}
    const Node &r = b.kids[0];
    a.kids.clear(); // expected-note 2 {{this call may move or free}}
    return r.value < 0; // expected-note 2 {{is used here}}
  });
}

void accepted(std::vector<Node> &v, Node init, std::vector<int> &ints) {
  std::sort(v, [](const Node &a, const Node &b) { return a.value < b.value; });
  std::sort(ints, [](const auto &a, const auto &b) { return a < b; });
  std::transform(v, [](const Node &n) { return n.value; });
  std::transform(v, copyChild);
  std::for_each(v, [&](Node &x) { x.value++; });
  std::vector<Node> out;
  std::for_each(v, [&out](const Node &x) { out.push_back(x); });
  int sum = 0;
  std::for_each(v, [&sum](const Node &x) { sum += x.value; });
  std::for_each(v, [count = 0](const Node &x) mutable { count += x.value; });
  std::for_each(v, [keep = CView()](const Node &n) { (void)n; });
  // Nothing changes the elements between calls.
  std::for_each(v, [keep = CView()](const Node &n) mutable { (void)n; });
  // A reference to a scalar is copied out.
  (void)std::accumulate(ints, 0, [](const int &acc, const int &) -> const int & { return acc; });
  // The result goes to the caller, not over an argument.
  std::transform(v, [](const Node &n) -> const Node & { return n; });
  std::for_each(v, Counter());
  (void)std::accumulate(v, init, [](const Node &acc, const Node &) { return acc; });
  (void)std::accumulate(v, init, [](Node acc, const Node &x) { acc.value += x.value; return acc; });
  const Node &m = std::max(v[0], v[1]);
  (void)m;
  std::ranges::sort(v, [](int a, int b) { return a < b; },
                    [](const Node &n) -> const int & { return n.value; });
}

// Views taken by value reach one element as references do; the signature
// rule refuses them too.
void refusedViews() {
  std::vector<std::span<Node>> r;
  std::sort(r, [](std::span<Node> x, std::span<Node> y) { // expected-error {{points into 'x'}} expected-error {{points into 'y'}} expected-error {{std::sort may call the callable with the same element as both arguments, and the callable}} expected-error {{this fills a container of writable views other than one view at a time}} expected-note {{add each view with push_back}}
    const Node &k = y[0].kids[0];
    x[0].kids.clear(); // expected-note 2 {{this call may move or free}}
    return k.value < 0; // expected-note 2 {{is used here}}
  });
}

// Safe C++ fix notes.
// expected-note@30 {{pass the object once}}
// expected-note@30 {{or copy what the call needs into a local first}}
// expected-note@31 {{make the lambda's parameters read-only: std::span<const T> for views, const references or}}
// expected-note@69 {{make the lambda's parameters read-only: std::span<const T> for views, const references or}}

// Safe C++ fix notes.
// expected-note@19 {{return by value}}
// expected-note@20 {{return by value}}
// expected-note@24 {{keep an index or an owned copy}}
// expected-note@25 {{keep an index or an owned copy}}
// expected-note@26 {{keep an index or an owned copy}}
