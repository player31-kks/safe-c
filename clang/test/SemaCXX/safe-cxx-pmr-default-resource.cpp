// std::pmr containers on the default memory resource are accepted: it lives
// as long as the program, so such a container owns its memory like the
// std:: container of the same name (returned, kept in a field, copied,
// moved, swapped, nested). Any other resource is refused: an arena type, a
// memory_resource* from anywhere but a direct get_default_resource() or
// new_delete_resource() call, a polymorphic_allocator on its own, a
// memory_resource subclass, allocate and set_default_resource. A container
// on an arena borrows it and could outlive it; that is not followed yet.
// REQUIRES: system-darwin
// RUN: %clang -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 -Xclang -verify -Xclang -verify-ignore-unexpected=note %s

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

std::pmr::vector<int> copyMoveSwap(std::pmr::vector<int> &a) {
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

std::pmr::vector<int> escapes() {
  std::pmr::monotonic_buffer_resource arena; // expected-error {{'std::monotonic_buffer_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'monotonic_buffer_resource' is not on the Safe C++ library list}}
  std::pmr::vector<int> v(&arena); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
  v.push_back(1);
  return v;
}

std::pmr::vector<int> movedOut() {
  std::pmr::monotonic_buffer_resource arena; // expected-error {{'std::monotonic_buffer_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'monotonic_buffer_resource' is not on the Safe C++ library list}}
  std::pmr::vector<std::pmr::string> w(&arena); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
  w.emplace_back("x");
  auto v2 = std::move(w);
  return {};
}

int released() {
  std::pmr::unsynchronized_pool_resource pool; // expected-error {{'std::unsynchronized_pool_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'unsynchronized_pool_resource' is not on the Safe C++ library list}}
  std::pmr::vector<int> v(&pool); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
  v.push_back(1);
  pool.release(); // expected-error {{'release' is not on the Safe C++ library list}}
  return v[0];
}

void stored(Index &ix) {
  std::pmr::synchronized_pool_resource pool; // expected-error {{'std::synchronized_pool_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'synchronized_pool_resource' is not on the Safe C++ library list}}
  ix.names = std::pmr::vector<std::pmr::string>(&pool); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
}

void containerBeforeArena(std::pmr::vector<int> &out) {
  std::pmr::vector<int> v;
  std::pmr::monotonic_buffer_resource arena; // expected-error {{'std::monotonic_buffer_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'monotonic_buffer_resource' is not on the Safe C++ library list}}
  std::pmr::vector<int> w(&arena); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
  v.swap(w);
  out.swap(w);
}

void sharedAcrossThreads() {
  std::pmr::monotonic_buffer_resource arena; // expected-error {{'std::monotonic_buffer_resource' is not on the Safe C++ library list}} expected-error {{holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}} expected-error {{'monotonic_buffer_resource' is not on the Safe C++ library list}}
  std::pmr::vector<int> v(&arena); // expected-error {{a std::pmr container may only use the default memory resource}} expected-error {{taking the address of an object is not allowed}}
  std::jthread t([&] { v.push_back(1); }); // expected-error {{is handed to a thread that does not own it}} expected-error {{a lambda that borrows and may outlive the call}}
}

// A resource the checker did not see made.
std::pmr::vector<int> fromLibrary() {
  std::pmr::vector<int> v(arena_of()); // expected-error {{a std::pmr container may only use the default memory resource}}
  v = std::pmr::vector<int>(arena_of()); // expected-error {{a std::pmr container may only use the default memory resource}}
  return v;
}

std::pmr::vector<int> fromParam(std::pmr::memory_resource *r) { // expected-error {{'std::memory_resource' is not on the Safe C++ library list}}
  std::pmr::vector<int> v(r); // expected-error {{a std::pmr container may only use the default memory resource}}
  return v;
}

std::pmr::vector<int> otherAllocator(const std::pmr::vector<int> &v) {
  std::pmr::vector<int> w(v.get_allocator()); // expected-error {{'std::vector::get_allocator' is not allowed in Safe C++}} expected-error {{a std::pmr container may only use the default memory resource}}
  return w;
}

std::pmr::vector<int> cond(bool b) {
  std::pmr::vector<int> v(b ? std::pmr::get_default_resource() : arena_of()); // expected-error {{a std::pmr container may only use the default memory resource}}
  return v;
}

int allocatorAlone() {
  std::pmr::polymorphic_allocator<int> a; // expected-error {{std::polymorphic_allocator is not allowed in Safe C++; use it only as a std::pmr container's allocator}}
  return 0;
}

void *rawAllocate() {
  return std::pmr::new_delete_resource()->allocate(16); // expected-error {{'allocate' is not on the Safe C++ library list}}
}

void setDefault() {
  std::pmr::set_default_resource(arena_of()); // expected-error {{'set_default_resource' is not on the Safe C++ library list}} expected-error {{a std::pmr container may only use the default memory resource}}
}

struct Mine : std::pmr::memory_resource { // expected-error {{'std::memory_resource' is not on the Safe C++ library list}}
  void *do_allocate(std::size_t, std::size_t) override;
  void do_deallocate(void *, std::size_t, std::size_t) override;
  bool do_is_equal(const std::pmr::memory_resource &) const noexcept override;
};
