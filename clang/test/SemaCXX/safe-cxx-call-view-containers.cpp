// A std container or optional of views passed to a call is compared with the
// other arguments by what its elements borrow, in both directions: a view of
// the parent next to a view of a child overlaps as much as two views of one
// object. It is a mutable argument unless every element view only reads.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
  void push_back(const T &);
};
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
};
template <class T> struct optional {
  optional();
  optional(T v);
  ~optional();
  T &operator*();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
struct Node {
  std::vector<Node> children;
  int value = 0;
};

// Writable view of the child in an optional, read-only view of the parent.
void optChild(std::optional<std::span<Node>> a, std::span<const Node> b);
void optChildRef(std::optional<std::span<Node>> a, const std::vector<Node> &b);
void writableChild() {
  std::vector<Node> roots;
  std::optional<std::span<Node>> a{std::span<Node>(roots[0].children)};
  optChild(a, std::span<const Node>(roots)); // expected-error {{'std::span<const Node>(roots)' overlaps another argument the callee takes as a mutable borrow; a write}}
}
void writableSame() {
  std::vector<Node> roots;
  std::optional<std::span<Node>> a{std::span<Node>(roots)};
  optChildRef(a, roots); // expected-error {{'roots' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}

// Read-only views of the parent in a container, writable view of the child.
void constParent(const std::vector<std::span<const Node>> &a, std::span<Node> b);
void constParentArr(std::array<std::span<const Node>, 1> a, std::vector<Node> &b);
void readParent() {
  std::vector<Node> roots;
  std::vector<std::span<const Node>> a;
  a.push_back(std::span<const Node>(roots));
  constParent(a, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}}
}
void readParentArr() {
  std::vector<Node> roots;
  std::array<std::span<const Node>, 1> a{std::span<const Node>(roots)};
  constParentArr(a, roots[0].children); // expected-error {{'roots[0].children' overlaps another argument the callee takes as a mutable borrow; a write through it could}}
}

// A container of writable views of ints writes too.
void ints(const std::vector<std::span<int>> &a, const std::vector<int> &b);
void writableInts() {
  std::vector<int> xs;
  std::vector<std::span<int>> a;
  a.push_back(std::span<int>(xs));
  ints(a, xs); // expected-error {{'xs' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}

// Accepted: only reads on both sides, or disjoint objects.
void readOnly(std::optional<std::span<const Node>> a, const std::vector<Node> &b);
void reads() {
  std::vector<Node> roots;
  std::optional<std::span<const Node>> a{std::span<const Node>(roots)};
  readOnly(a, roots);
  readOnly(a, roots[0].children);
}
void disjoint() {
  std::vector<Node> left, right;
  std::optional<std::span<Node>> a{std::span<Node>(left)};
  optChildRef(a, right);
}

// Safe C++ fix notes.
// expected-note@13 {{pass the object once}}
// expected-note@13 {{or copy what the call needs into a local first}}
// expected-note@18 {{pass the object once}}
// expected-note@18 {{or copy what the call needs into a local first}}
// expected-note@28 {{pass the object once}}
// expected-note@28 {{or copy what the call needs into a local first}}
// expected-note@33 {{pass the object once}}
// expected-note@33 {{or copy what the call needs into a local first}}
// expected-note@42 {{pass the object once}}
// expected-note@42 {{or copy what the call needs into a local first}}
