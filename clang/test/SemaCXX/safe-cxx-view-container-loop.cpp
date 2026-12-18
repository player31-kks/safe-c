// A range-for binds its variable to a different element on each pass, so
// views of the variable taken on different passes do not overlap, and a
// container of writable views can be built in a loop (Rust's iter_mut and
// push). Only views of the variable itself or a part of it, over a container
// that owns its elements and that the body does not name, count as apart.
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
  T *begin();
  T *end();
  void push_back(const T &);
  void clear();
};
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
  T *begin();
  T *end();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(const vector<U> &v [[clang::lifetimebound]]);
  template <unsigned long N> span(array<T, N> &a [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
  T *begin() const;
  T *end() const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct Node {
  std::vector<Node> children;
  std::vector<Node> more;
  int value = 42;
};

using Views = std::vector<std::span<Node>>;

void visit(Views views);

// Accepted: each pass views a different element.
void groups(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &x : g)
    views.push_back(std::span<Node>(x));
  visit(views);
}
void children(std::vector<Node> &nodes) {
  Views views;
  for (auto &n : nodes)
    views.push_back(std::span<Node>(n.children));
  visit(views);
}
void typed(std::vector<Node> &nodes) {
  Views views;
  for (Node &n : nodes)
    views.push_back(std::span<Node>(n.children));
  visit(views);
}
void fixed(std::array<std::vector<Node>, 3> &a) {
  Views views;
  for (auto &x : a)
    views.push_back(std::span<Node>(x));
  visit(views);
}
void local_array() {
  std::array<std::vector<Node>, 3> a;
  Views views;
  for (auto &x : a)
    views.push_back(std::span<Node>(x));
  visit(views);
}
void over_span(std::span<Node> s) {
  Views views;
  for (auto &n : s)
    views.push_back(std::span<Node>(n.children));
  visit(views);
}
// Changing the pass's own element before viewing it.
void grow_then_view(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &row : g) {
    row.push_back(Node());
    views.push_back(std::span<Node>(row));
  }
  visit(views);
}
// Two different parts of the same element.
void two_fields(std::vector<Node> &nodes) {
  Views views;
  for (auto &n : nodes) {
    views.push_back(std::span<Node>(n.children));
    views.push_back(std::span<Node>(n.more));
  }
  visit(views);
}
// A grid: the inner loop's elements are apart within a row, and rows apart.
void grid(std::vector<std::vector<std::vector<Node>>> &rows) {
  Views views;
  for (auto &row : rows)
    for (auto &cell : row)
      views.push_back(std::span<Node>(cell));
  visit(views);
}
struct Holder {
  std::vector<std::vector<Node>> items;
  void gather() {
    Views views;
    for (auto &x : items)
      views.push_back(std::span<Node>(x));
    visit(views);
  }
};

// Refused: the same element twice in one pass.
void twice_one_pass(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &x : g) {
    views.push_back(std::span<Node>(x));
    views.push_back(std::span<Node>(x)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
  }
}
// Refused: a view of the container itself, not of the element.
void whole_container(std::vector<std::vector<Node>> &g) {
  std::vector<std::span<std::vector<Node>>> views;
  for (auto &x : g)
    views.push_back(std::span<std::vector<Node>>(g)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
void whole_container_and_element(std::vector<Node> &nodes) {
  Views views;
  views.push_back(std::span<Node>(nodes));
  for (auto &n : nodes)
    views.push_back(std::span<Node>(n.children)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
// Refused: one fixed element, the same on every pass.
void fixed_element(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &x : g)
    views.push_back(std::span<Node>(g[0])); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
// Refused: the body changes the container, so the loop is judged as before
// (the change also moves the elements the views point into).
void grows(std::vector<std::vector<Node>> &g) { // expected-error {{'views' points into 'g'}} expected-error {{'x' points into 'g'}}
  Views views;
  for (auto &x : g) {
    views.push_back(std::span<Node>(x)); // expected-error {{this view overlaps one already in the container; a function given the container could}} expected-note 2 {{is used here}}
    g.push_back(std::vector<Node>()); // expected-note 2 {{this call may move or free what 'g' holds}}
  }
}
// Refused: nested loops over one container visit an element twice.
void nested(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &a : g) {
    views.push_back(std::span<Node>(a)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
    for (auto &b : g)
      views.push_back(std::span<Node>(b)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
  }
}
// Refused: a second loop over the container revisits the first's elements.
void two_loops(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto &a : g)
    views.push_back(std::span<Node>(a));
  for (auto &b : g)
    views.push_back(std::span<Node>(b)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
// Refused: the same loop run again by an outer loop revisits its elements.
void rerun(std::vector<std::vector<Node>> &g, int n) {
  Views views;
  for (int i = 0; i < n; ++i)
    for (auto &a : g)
      views.push_back(std::span<Node>(a)); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
// Refused: a view kept from an earlier pass, added again.
void kept(std::vector<std::vector<Node>> &g) {
  Views views;
  std::span<Node> last;
  for (auto &x : g) {
    views.push_back(last); // expected-error {{this view overlaps one already in the container; a function given the container could}}
    last = std::span<Node>(x);
  }
}
// Refused: a container of views. Its elements may view the same memory.
void of_views(std::vector<std::span<Node>> c) {
  Views views;
  for (const auto &v : c)
    views.push_back(v); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}
// Refused: a copy of the element is a new local each pass, not an element of
// the container, and is gone by the next pass.
void by_copy(std::vector<std::vector<Node>> &g) {
  Views views;
  for (auto x : g) // expected-note {{destroyed here}}
    views.push_back(std::span<Node>(x)); // expected-error {{this view overlaps one already in the container; a function given the container could}} expected-error {{'x' does not live long enough}} expected-note {{later used here}}
}

// Safe C++ fix notes.
// expected-note@92 {{keep views that overlap in separate containers}}
// expected-note@92 {{or store indices}}
// expected-note@99 {{keep views that overlap in separate containers}}
// expected-note@99 {{or store indices}}
// expected-note@105 {{keep views that overlap in separate containers}}
// expected-note@105 {{or store indices}}
// expected-note@111 {{keep views that overlap in separate containers}}
// expected-note@111 {{or store indices}}
// expected-note@118 {{keep views that overlap in separate containers}}
// expected-note@118 {{or store indices}}
// expected-note@126 {{keep views that overlap in separate containers}}
// expected-note@126 {{or store indices}}
// expected-note@128 {{keep views that overlap in separate containers}}
// expected-note@128 {{or store indices}}
// expected-note@137 {{keep views that overlap in separate containers}}
// expected-note@137 {{or store indices}}
// expected-note@144 {{keep views that overlap in separate containers}}
// expected-note@144 {{or store indices}}
// expected-note@151 {{keep views that overlap in separate containers}}
// expected-note@151 {{or store indices}}
// expected-note@159 {{keep views that overlap in separate containers}}
// expected-note@159 {{or store indices}}
// expected-note@166 {{keep views that overlap in separate containers}}
// expected-note@166 {{or store indices}}
