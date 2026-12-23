// std::pmr containers on the default memory resource are accepted: it lives
// as long as the program, so such a container owns its memory like the
// std:: container of the same name (returned, kept in a field, copied,
// moved, swapped, nested). Any other resource is refused: an arena type, a
// memory_resource* from anywhere but a direct get_default_resource() or
// new_delete_resource() call, a polymorphic_allocator on its own, a
// memory_resource subclass, allocate and set_default_resource. A container
// on an arena is followed in safe-cxx-pmr-arena.cpp.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 -Xclang -verify -Xclang -verify-ignore-unexpected=note %s

#include <map>
#include <memory_resource>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// A library function (no body: not checked) handing out some resource.
std::pmr::memory_resource *arena_of();

// Accepted: the default resource.

std::pmr::vector<int> make() {
  std::pmr::vector<int> v;
  v.push_back(1);
  return v;
}

std::pmr::vector<int> explicitDefault() {
  std::pmr::vector<int> v(std::pmr::get_default_resource());
  std::pmr::string s("x", std::pmr::new_delete_resource());
  v.push_back((int)s.size());
  return v;
}

struct Index {
  std::pmr::vector<std::pmr::string> names;
  std::pmr::map<int, std::pmr::string> byId;
};

Index makeIndex() {
  Index ix;
  ix.names.emplace_back("a");
  ix.byId[1] = "b";
  return ix;
}

std::pmr::vector<std::pmr::string> nested() {
  std::pmr::vector<std::pmr::string> v;
  v.emplace_back("x");
  v.push_back(std::pmr::string("y"));
  return v;
}

std::pmr::string moveElement() {
  std::pmr::vector<std::pmr::string> w;
  w.emplace_back("x");
  std::pmr::string s = std::move(w[0]);
  return s;
}

std::pmr::vector<int> copyMoveSwap() {
  std::pmr::vector<int> a;
  std::pmr::vector<int> b;
  b.push_back(1);
  a.swap(b);
  std::swap(a, b);
  std::pmr::vector<int> c(std::move(b));
  std::pmr::vector<int> d(c);
  a = d;
  return c;
}

// Refused: anything but the default resource.

// A caller's container may be on an arena: a swap with it is refused.
void swapParam(std::pmr::vector<int> &out) {
  std::pmr::vector<int> d;
  out.swap(d); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
}

// A resource the checker did not see made.
std::pmr::vector<int> fromLibrary() {
  std::pmr::vector<int> v(arena_of()); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  v = std::pmr::vector<int>(arena_of()); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  return v;
}

std::pmr::vector<int> fromParam(std::pmr::memory_resource *r) { // expected-error {{parameter in intra-TU function should be marked [[clang::lifetimebound}}
  std::pmr::vector<int> v(r); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  return v;
}

std::pmr::vector<int> otherAllocator(const std::pmr::vector<int> &v) {
  std::pmr::vector<int> w(v.get_allocator()); // expected-error {{a std::pmr container or arena may only use the default memory resource}} expected-error {{'std::vector::get_allocator' is not allowed in Safe C++: it has no Saf}}
  return w;
}

std::pmr::vector<int> cond(bool b) {
  std::pmr::vector<int> v(b ? std::pmr::get_default_resource() : arena_of()); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  return v;
}

int allocatorAlone() {
  std::pmr::polymorphic_allocator<int> a; // expected-error {{std::polymorphic_allocator is not allowed in Safe C++; use it only as }}
  return 0;
}

void *rawAllocate() {
  return std::pmr::new_delete_resource()->allocate(16); // expected-error {{'std::memory_resource::allocate' is not allowed in Safe C++: it has no}}
}

void setDefault() {
  std::pmr::set_default_resource(arena_of()); // expected-error {{a std::pmr container or arena may only use the default memory resource}} expected-error {{'set_default_resource' is not on the Safe C++ library list; the checke}}
}

struct Mine : std::pmr::memory_resource { // expected-error {{std::memory_resource is not allowed in Safe C++; a class may not deriv}}
  void *do_allocate(std::size_t, std::size_t) override;
  void do_deallocate(void *, std::size_t, std::size_t) override;
  bool do_is_equal(const std::pmr::memory_resource &) const noexcept override;
};
