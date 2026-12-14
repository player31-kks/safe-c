// The checker tracks a container of views as one borrow and never compares
// its elements with each other, so two writable views in it may overlap.
// When the viewed elements own memory, growing a vector through one view
// frees the buffer the other still reads.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  vector(const vector &);
  ~vector();
  T &operator[](unsigned long i);
  void reserve(unsigned long n);
  void push_back(const T &);
};
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
};
template <class T> struct optional {
  optional();
  ~optional();
};
template <class T> struct [[gsl::Pointer]] span {
  span(vector<T> &v [[clang::lifetimebound]]);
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
struct Point {
  int x = 0, y = 0;
};

using Views = std::vector<std::span<Node>>;

void visit(Views views) { // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
  views[0][0].children.reserve(100);
  (void)views[1][0].value;
}

void build() {
  std::array<Node, 1> roots;
  Views views; // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
  views.push_back(std::span<Node>(roots));
  views.push_back(std::span<Node>(roots[0].children));
}

void arrays(std::array<std::span<Node>, 2> a);   // declaration only: not checked
void arrays2(std::array<std::span<Node>, 2> a) {} // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
void spans(std::span<std::span<Node>> s) {}      // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}

// Unnamed: the library hands two of the views to one callback.
void temporary(std::array<Node, 1> &roots) {
  (void)std::is_sorted(std::vector<std::span<Node>>(), // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}
                       [](std::span<Node> a, std::span<Node> b) { return true; });
}
std::vector<std::span<Node>> make(); // declaration only: not checked
std::vector<std::span<Node>> make2() { return {}; } // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}

// A checked view class with a writable span field is judged the same way.
struct [[gsl::Pointer]] NodeView {
  std::span<Node> s;
  NodeView(std::span<Node> s) : s(s) {}
};
void views_of_class(std::vector<NodeView> v) {} // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}

struct [[gsl::Pointer]] NodeRef {
  Node &n;
  NodeRef(Node &n) : n(n) {}
};
void refs(std::vector<NodeRef> v) {} // expected-error {{a container of several views that can write elements owning memory is not allowed in Safe C++}}

// Still allowed: read-only views, views of elements that own nothing, and an
// optional, which holds one view at most.
void ok1(std::vector<std::span<const Node>> v) {}
void ok2(std::vector<std::span<Point>> v) {}
void ok3(std::vector<std::span<int>> v) {}
void ok4(std::optional<std::span<Node>> v) {}
