// A container of views that can write memory-owning elements is one borrow
// to the checker, which never compares its elements with each other. Two
// overlapping views in it would let a callee grow a vector through one and
// read freed memory through the other. So every view is checked as it enters
// the container (as the call rule checks arguments), and anything that may
// put one view into several elements is refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  vector(unsigned long n, const T &v);
  vector(const vector &);
  ~vector();
  T &operator[](unsigned long i);
  void reserve(unsigned long n);
  void push_back(const T &);
  template <class... A> void emplace_back(A &&...a);
  void assign(unsigned long n, const T &v);
  void resize(unsigned long n, const T &v);
  void clear();
};
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
  void fill(const T &v);
};
template <class T> struct optional {
  optional();
  ~optional();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(const vector<U> &v [[clang::lifetimebound]]);
  template <unsigned long N> span(array<T, N> &a [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
template <class R, class F> bool is_sorted(R &&r, F f);
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

using Views = std::vector<std::span<Node>>;

// A callee may rely on the elements being disjoint.
void visit(Views views) {
  views[0][0].children.reserve(100);
  (void)views[1][0].value;
}
void visit2(std::vector<std::span<std::vector<int>>> views) {}
void arrays(std::array<std::span<Node>, 2> a) {}
void spans(std::span<std::span<Node>> s) {}

// The reported program: the second view points into the first one's element.
void nested() {
  std::array<Node, 1> roots;
  Views views;
  views.push_back(std::span<Node>(roots));
  views.push_back(std::span<Node>(roots[0].children)); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
  visit(views);
}

void disjoint(std::vector<Node> &a, std::vector<Node> &b) {
  Views views;
  views.push_back(std::span<Node>(a));
  views.push_back(std::span<Node>(b));
  visit(views);
  std::array<std::span<Node>, 2> arr{std::span<Node>(a), std::span<Node>(b)};
  arrays(arr);
}

void locals() {
  std::vector<Node> a, b;
  Views views;
  views.push_back(std::span<Node>(a));
  views.emplace_back(b);
  visit(views);
}

void twice(std::span<Node> s) {
  Views views;
  views.push_back(s);
  views.push_back(s); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}

void emplace_twice(std::vector<Node> &a) {
  Views views;
  views.emplace_back(a);
  views.emplace_back(a); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}

// Copying one element into another slot.
void copy_element(Views views) {
  std::span<Node> first = views[0];
  views.push_back(first); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}
void assign_element(Views views) {
  views[1] = views[0]; // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}
void assign_element_ok(Views views, std::span<Node> s) { views[1] = s; }

// A view added in a loop overlaps the one added on the previous pass.
void loop(std::span<Node> s) {
  Views views;
  for (int i = 0; i < 2; ++i)
    views.push_back(s); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}

// clear() empties the container, so the view may go in again.
void cleared(std::vector<Node> &a) {
  Views views;
  views.push_back(std::span<Node>(a));
  views.clear();
  views.push_back(std::span<Node>(a));
}

// Duplication: one view copied into several elements.
void fill_ctor(std::span<Node> s) {
  Views v(2, s); // expected-error {{filling a container of views that can write elements owning memory other than one view at a time is not allowed in Safe C++}}
}
void fill_ctor_temporary(std::span<Node> s) {
  (void)std::is_sorted(std::vector<std::span<Node>>(2, s), // expected-error {{filling a container of views that can write elements owning memory other than one view at a time is not allowed in Safe C++}}
                       [](std::span<Node> a, std::span<Node> b) { return true; }); // expected-error {{a callable of two or more writable reference parameters handed to a library function is not allowed in Safe C++}}
}
void assign_n(Views v, std::span<Node> s) {
  v.assign(2, s); // expected-error {{filling a container of views that can write elements owning memory other than one view at a time is not allowed in Safe C++}}
}
void resize_n(Views v, std::span<Node> s) {
  v.resize(2, s); // expected-error {{filling a container of views that can write elements owning memory other than one view at a time is not allowed in Safe C++}}
}
void array_fill(std::span<Node> s) {
  std::array<std::span<Node>, 2> a{};
  a.fill(s); // expected-error {{filling a container of views that can write elements owning memory other than one view at a time is not allowed in Safe C++}}
}

// A braced list compares its elements pairwise.
void braced_same(std::span<Node> s) {
  std::array<std::span<Node>, 2> a{s, s}; // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}
void braced_temporary(std::array<Node, 1> &roots) {
  (void)std::is_sorted(
      std::array<std::span<Node>, 2>{std::span<Node>(roots),
                                     std::span<Node>(roots[0].children)}, // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
      [](std::span<Node> a, std::span<Node> b) { return true; }); // expected-error {{a callable of two or more writable reference parameters handed to a library function is not allowed in Safe C++}}
}

// A value returned by a function whose body the checker cannot see is
// refused by type, wherever it goes.
Views make();
void unseen() {
  (void)std::is_sorted(make(), // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
                       [](std::span<Node> a, std::span<Node> b) { return true; }); // expected-error {{a callable of two or more writable reference parameters handed to a library function is not allowed in Safe C++}}
  Views named = make(); // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
  visit(make());        // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
}
Views make2() { return Views(); }
void seen() { visit(make2()); }

// A checked view class with a writable field is judged the same way, and so
// is one that mixes a writable and a read-only field: each element can move
// memory, so a read-only part of one may not overlap a writable part of
// another, in either order.
struct [[gsl::Pointer]] NodeView {
  std::span<Node> s;
  NodeView(std::span<Node> s) : s(s) {}
};
void views_of_class(std::span<Node> s) {
  std::vector<NodeView> v;
  NodeView a(s);
  v.push_back(a);
  v.push_back(a); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}
struct [[gsl::Pointer]] Mixed {
  std::span<Node> w;
  std::span<const Node> r;
  Mixed(std::span<Node> w, std::span<const Node> r) : w(w), r(r) {}
};
void mixed1(std::array<Node, 1> &roots, std::vector<Node> &other) {
  std::vector<Mixed> v;
  v.push_back(Mixed(std::span<Node>(roots), std::span<const Node>()));
  v.push_back(Mixed(std::span<Node>(other), std::span<const Node>(roots[0].children))); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}}
}
// Here the call rule also sees Mixed's constructor given a writable view of
// roots while v reads into it.
void mixed2(std::array<Node, 1> &roots, std::vector<Node> &other) { // expected-error {{'v' points into 'roots'}}
  std::vector<Mixed> v;
  v.push_back(Mixed(std::span<Node>(other), std::span<const Node>(roots[0].children)));
  v.push_back(Mixed(std::span<Node>(roots), std::span<const Node>())); // expected-error {{a view that overlaps one already in the container is not allowed in Safe C++}} expected-note 2 {{}}
}

// Not multi-borrow values: read-only views, views of elements that own
// nothing, and an optional, which holds one view at most.
void ok1(std::span<const Node> s) {
  std::vector<std::span<const Node>> v;
  v.push_back(s);
  v.push_back(s);
}
void ok2(std::vector<std::span<int>> v) {}
void ok3(std::optional<std::span<Node>> v) {}

// Two containers of views, or a container and a view, passed as different
// arguments: each container's elements are apart, but the callee may grow
// memory through one argument and read through the other, so the arguments
// are compared by what their elements borrow, however they are passed.
void take2(Views x, Views y);
void take2c(const Views &x, const Views &y);
void takeSpan(Views x, std::span<Node> y);
void takeNode(Views x, Node &n);
void twoA(std::array<Node, 1> &roots) { // expected-error {{points into 'roots'}}
  Views v1, v2;
  v1.push_back(std::span<Node>(roots));
  v2.push_back(std::span<Node>(roots[0].children));
  take2(v1, v2); // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++}} expected-note 2 {{}}
}
void twoB(std::array<Node, 1> &roots) { // expected-error {{points into 'roots'}}
  Views v1, v2;
  v1.push_back(std::span<Node>(roots));
  v2.push_back(std::span<Node>(roots[0].children));
  take2c(v1, v2); // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++}} expected-note 2 {{}}
}
void twoC(std::array<Node, 1> &roots) { // expected-error {{points into 'roots'}}
  Views v1;
  v1.push_back(std::span<Node>(roots));
  takeSpan(v1, std::span<Node>(roots[0].children)); // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++}} expected-note 2 {{}}
}
void twoD(std::array<Node, 1> &roots) {
  Views v1;
  v1.push_back(std::span<Node>(roots));
  takeNode(v1, roots[0]); // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++}}
}
void twoOk(std::array<Node, 1> &roots, std::vector<Node> &other) {
  Views v1, v3;
  v1.push_back(std::span<Node>(roots));
  v3.push_back(std::span<Node>(other));
  take2(v1, v3);
}
