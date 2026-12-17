// REQUIRES: system-darwin
// RUN: %clang -std=c++20 -fsyntax-only -fsafe-cxx -Xclang -verify %s

// Three common idioms Safe C++ refuses get an error that names a rewrite it
// accepts. Each rewrite below compiles with no diagnostics.

#include <map>
#include <string>
#include <utility>
#include <vector>

struct S { std::string s; };

// Assigning one element of a container to another.
void copy_element(std::vector<S> &v) {
  v[0] = v[1]; // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++; copy the element into a temporary first: write 'S(v[1])' instead}}
}
void copy_element_ok(std::vector<S> &v) { v[0] = S(v[1]); }

struct Holder {
  std::vector<S> v;
  void copy_field_element() {
    v.front() = v.at(2); // expected-error {{copy the element into a temporary first: write 'S(v.at(2))' instead}}
  }
  void copy_field_element_ok() { v.front() = S(v.at(2)); }
};

// Swap-and-pop: move the last element over element i, then drop the last.
void swap_and_pop(std::vector<S> &v, size_t i) {
  v[i] = std::move(v.back()); // expected-error {{an argument that overlaps a mutable reference argument is not allowed in Safe C++; move the element into a local variable first: write 'S last = std::move(v.back());' before this statement and use 'std::move(last)' in its place}}
  v.pop_back();
}
// Popping after the assignment keeps i == v.size() - 1 correct too.
void swap_and_pop_ok(std::vector<S> &v, size_t i) {
  S last = std::move(v.back());
  v[i] = std::move(last);
  v.pop_back();
}

// Elements of two different containers are not an overlap; no hint needed.
void two_containers_ok(std::vector<S> &v, std::vector<S> &w) { v[0] = w[1]; }

// The pair<iterator, bool> try_emplace and insert return holds a borrow.
void try_emplace_bind(std::map<int, S> &m, int k, S val) {
  auto [it, ok] = m.try_emplace(k, val); // expected-error {{a variable whose type holds a borrow inside a class is not allowed in Safe C++; keep only the bool: write 'bool inserted = m.try_emplace(k, val).second;' instead, and look the element up afterwards with find}} \
                                         // expected-error {{a temporary of a class that holds a borrow is not allowed in Safe C++; keep only the bool: write 'bool inserted = m.try_emplace(k, val).second;' instead, and look the element up afterwards with find}}
  (void)it;
  (void)ok;
}
void insert_first(std::map<int, S> &m, int k, S val) {
  auto it = m.insert({k, val}).first; // expected-error {{a temporary of a class that holds a borrow is not allowed in Safe C++; keep only the bool: write 'bool inserted = m.insert({k, val}).second;' instead, and look the element up afterwards with find}}
  (void)it;
}
void try_emplace_ok(std::map<int, S> &m, int k, S val) {
  bool inserted = m.try_emplace(k, val).second;
  auto it = m.find(k);
  (void)inserted;
  (void)it;
}
