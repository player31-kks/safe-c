// A static const table may point at other static const tables, string
// literals or null: what it reaches lives forever and never changes.

// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -Wno-array-bounds -verify %s

struct R { unsigned short lo = 0, hi = 0; };
struct [[gsl::Pointer]] G {
  const char *name = nullptr;
  const R *r = nullptr;
  int n = 0;
  const R *first() const { return r; }
};

static const R Greek[] = {{880, 883}, {885, 887}};
const G groups[] = {{"Greek", Greek, 2}, {"None", nullptr, 0}};
constexpr G one = {"Greek", Greek, 2};
// A declaration alone may name a definition in an unchecked file.
extern const G later[]; // expected-error {{a static or global that holds a reference, pointer, view or iterator}}
struct S { static const G member[]; }; // expected-error {{a static or global that holds a reference, pointer, view or iterator}}
const G S::member[] = {{"x", Greek, 2}};

int rows(int i) { return groups[i].n + groups[1].first()->hi + one.n; }
int pastEnd() { return groups[2].n; } // expected-error {{a constant index outside the table}}

static R mutableRanges[] = {{1, 2}}; // expected-error {{'mutableRanges' is a mutable global or static; any function could change it while a}}
const G toMutable[] = {{"m", mutableRanges, 1}}; // expected-error {{a static that holds a pointer or reference to something other than a static const table, a string literal or null}}

const G onePast[] = {{"e", Greek + 2, 0}}; // expected-error {{pointer arithmetic}} \
                                          // expected-error {{a static that holds a pointer or reference to something other than a static const table}}

static const R *const ptrToConst = Greek;
const R *const *const ptrToPtr = &ptrToConst; // expected-error {{taking the address of an object}}

G notConst[] = {{"g", Greek, 2}}; // expected-error {{a static or global that holds a reference, pointer, view or iterator}} \
                                  // expected-error {{is a mutable global or static; any function could change it}}

thread_local const G perThread = {"t", Greek, 2}; // expected-error {{a static or global that holds a reference, pointer, view or iterator}}

struct T { int x = 0; };
// A reference global is refused as a mutable global already.
const T &temp = T{}; // expected-error {{a static that holds a pointer or reference to something other than a static const table}} \
                     // expected-error {{is a mutable global or static; any function could change it}}

int readLater() { return later[0].n; } // expected-error {{'later[0]' indexes a C array or raw pointer; nothing checks that the index is in bounds}}

// Safe C++ fix notes.
// expected-note@25 {{pass it as a parameter}}
// expected-note@25 {{or make it const}}
// expected-note@25 {{or, for a number, bool or enum shared across threads, use std::atomic<T>}}
// expected-note@34 {{pass it as a parameter}}
// expected-note@34 {{or make it const}}
// expected-note@34 {{or, for a number, bool or enum shared across threads, use std::atomic<T>}}
// expected-note@41 {{pass it as a parameter}}
// expected-note@41 {{or make it const}}
// expected-note@41 {{or, for a number, bool or enum shared across threads, use std::atomic<T>}}
// expected-note@44 {{use std::array, std::vector or std::span, whose operator[] is checked}}

// Safe C++ fix notes.
// expected-note@18 {{keep an owning value}}
// expected-note@18 {{or a constexpr std::string_view from a literal}}
// expected-note@19 {{keep an owning value}}
// expected-note@19 {{or a constexpr std::string_view from a literal}}
// expected-note@26 {{point only at compile-time const statics}}
// expected-note@26 {{or store an index}}
// expected-note@28 {{use std::span, a container or an index}}
// expected-note@28 {{point only at compile-time const statics}}
// expected-note@28 {{or store an index}}
// expected-note@32 {{use a reference}}
// expected-note@34 {{keep an owning value}}
// expected-note@34 {{or a constexpr std::string_view from a literal}}
// expected-note@37 {{keep an owning value}}
// expected-note@37 {{or a constexpr std::string_view from a literal}}
// expected-note@41 {{point only at compile-time const statics}}
// expected-note@41 {{or store an index}}
