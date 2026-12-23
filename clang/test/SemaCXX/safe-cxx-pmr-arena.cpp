// std::pmr arenas: a container built on a local arena borrows it, so the
// lifetime checker keeps it from outliving the arena, from being used after
// release(), and from being swapped with a container on another resource.
// One case per operation of the Lean model (safe-c-lean/SafeCxx/Pmr.lean),
// accepted and refused.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 -Xclang -verify -Xclang -verify-ignore-unexpected=note %s

#include <list>
#include <map>
#include <memory_resource>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// arena, make, use, drop, kill: the containers end before the arena.
int makeUse() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena);
  v.push_back(1);
  std::pmr::map<std::pmr::string, int> m(&arena);
  m["a"] = 2;
  std::pmr::vector<std::pmr::string> names(&arena);
  names.emplace_back("x");
  return v[0] + m["a"] + (int)names[0].size();
}

int pools() {
  std::pmr::unsynchronized_pool_resource pool;
  std::pmr::synchronized_pool_resource shared;
  std::pmr::vector<int> a(&pool);
  std::pmr::vector<int> b(&shared);
  a.push_back(1);
  b.push_back(2);
  return a[0] + b[0];
}

// An arena on an arena: the inner one borrows the outer.
int upstream() {
  std::pmr::monotonic_buffer_resource outer;
  std::pmr::monotonic_buffer_resource inner(&outer);
  std::pmr::vector<int> v(&inner);
  v.push_back(1);
  return v[0];
}

// copy: the copy is on the default resource, so it may be returned.
std::pmr::vector<int> copyOut() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena);
  v.push_back(1);
  std::pmr::vector<int> c(v);
  return c;
}

std::pmr::string copyElement() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<std::pmr::string> v(&arena);
  v.emplace_back("x");
  std::pmr::string s = v[0];
  return s;
}

// assign: the target keeps its own resource.
std::pmr::vector<int> assignOut() {
  std::pmr::vector<int> out;
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena);
  v.push_back(1);
  out = v;
  out = std::move(v);
  return out;
}

std::pmr::vector<std::pmr::string> pushMovedElement() {
  std::pmr::vector<std::pmr::string> out;
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<std::pmr::string> v(&arena);
  v.emplace_back("x");
  out.push_back(v[0]);
  return out;
}

// release once nothing is on the arena any more.
int releaseAfter() {
  std::pmr::monotonic_buffer_resource arena;
  int n = 0;
  {
    std::pmr::vector<int> v(&arena);
    v.push_back(1);
    n = v[0];
  }
  arena.release();
  std::pmr::vector<int> w(&arena);
  w.push_back(n);
  return w[0];
}

// swap: both on one arena, or both on the default resource.
int swapSame() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> a(&arena);
  std::pmr::vector<int> b(&arena);
  a.swap(b);
  std::swap(a, b);
  std::pmr::vector<int> c;
  std::pmr::vector<int> d(std::pmr::get_default_resource());
  c.swap(d);
  std::pmr::vector<int> e(std::move(a));
  e.swap(b); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
  return (int)e.size();
}

// ret: a container on the caller's arena may be returned.
std::pmr::vector<int> onCallers(std::pmr::memory_resource *r [[clang::lifetimebound]]) {
  std::pmr::vector<int> v(r);
  v.push_back(1);
  return v;
}

int callsWithArena() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v = onCallers(&arena);
  return v[0];
}

// A field not marked [[clang::lifetime]] is on the default resource, so a
// resource parameter may not build it.
struct Buffer {
  std::pmr::vector<int> data;
  explicit Buffer(std::pmr::memory_resource *r [[clang::lifetimebound]]) : data(r) {} // expected-error {{this std::pmr container may be on an arena; a std::pmr field or by-val}}
};

// Refused: each would touch a released arena or mix resources.

// ret: the container would outlive its arena.
std::pmr::vector<int> escapes() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena); // expected-error {{stack memory associated with local variable 'arena' is returned}}
  v.push_back(1);
  return v;
}

// move: the target takes the arena.
std::pmr::vector<int> moveThenEscape() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena); // expected-error {{stack memory associated with local variable 'arena' is returned}}
  auto w = std::move(v);
  return w;
}

std::pmr::string moveElementEscape() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<std::pmr::string> v(&arena); // expected-error {{stack memory associated with local variable 'arena' is returned}}
  v.emplace_back("x");
  std::pmr::string s = std::move(v[0]);
  return s;
}

// release while a container is still on the arena.
int releaseLive() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena); // expected-error {{'v' points into 'arena', which a later call may move or free before 'v}}
  v.push_back(1);
  arena.release();
  return v[0];
}

// The container's destructor frees through the released arena.
void releaseBeforeDestroy() {
  std::pmr::unsynchronized_pool_resource pool;
  std::pmr::vector<int> v(&pool); // expected-error {{local variable 'pool' is later invalidated}}
  v.push_back(1);
  pool.release();
}

// kill: the arena ends first (declared in an inner scope).
void arenaEndsFirst(std::pmr::vector<std::pmr::vector<int>> &keep) {
  std::pmr::vector<int> *p = nullptr;
  (void)p;
  {
    std::pmr::monotonic_buffer_resource arena;
    std::pmr::vector<int> v(&arena);
    keep.push_back(std::move(v));
  }
}

struct Holder {
  std::pmr::vector<int> v;
};

Holder storeInStruct() {
  std::pmr::monotonic_buffer_resource arena;
  Holder h{std::pmr::vector<int>(&arena)}; // expected-error {{this std::pmr container may be on an arena; a std::pmr field or by-val}}
  return h;
}

std::vector<std::pmr::vector<int>> storeInStdVector() { // expected-error {{returning a class that holds a reference, pointer, view or iterator and}} expected-note {{use your own class with [[clang::lifetime_params(a)]]}}
  std::pmr::monotonic_buffer_resource arena;
  std::vector<std::pmr::vector<int>> out; // expected-error {{'out' holds a borrow inside a class that doesn't declare lifetime parameters}} expected-error {{a temporary of a class that holds a borrow is not allowed in Safe C++;}}
  std::pmr::vector<int> v(&arena);
  out.push_back(std::move(v));
  return out;
}

// swap across resources.
void swapAcross(std::pmr::vector<int> &out) {
  std::pmr::monotonic_buffer_resource a1, a2;
  std::pmr::vector<int> x(&a1);
  std::pmr::vector<int> y(&a2);
  x.swap(y); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
  std::swap(x, y); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
  std::pmr::vector<int> d;
  d.swap(x); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
  out.swap(d); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
}

void spliceAcross() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::list<int> a(&arena);
  std::pmr::list<int> b;
  a.merge(b); // expected-error {{these std::pmr containers may be on different memory resources; swappi}}
}

// A resource the checker did not see made.
std::pmr::memory_resource *arena_of();
int unseen(std::pmr::memory_resource *r) {
  std::pmr::vector<int> v(arena_of()); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  std::pmr::vector<int> w(r); // expected-error {{a std::pmr container or arena may only use the default memory resource}}
  return (int)(v.size() + w.size());
}

// threads: an arena is not thread-safe, and a container on it borrows it.
void sharedAcrossThreads() {
  std::pmr::monotonic_buffer_resource arena;
  std::pmr::vector<int> v(&arena);
  std::jthread t([&] { v.push_back(1); }); // expected-error {{'[&] { v.push_back(1); }' is handed to a thread that does not own it; }} expected-error {{a lambda that borrows and may outlive the call is not allowed in Safe }}
  v.push_back(2);
}

std::pmr::vector<std::string_view> viewsOnArena();
