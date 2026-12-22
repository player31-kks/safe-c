// The ownership check knows only where a macro is expanded, so an __unsafe
// block in a macro must not cover an '_Unchecked' pointer followed beside it.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
struct s { int v; };
#define BESIDE(p, r) __unsafe { r = *(p); } r += *(p)
#define BESIDE_FIELD(p, r) __unsafe { r = (p)->v; } r += (p)->v
#define INSIDE(p, r) do { __unsafe { r = (p)->v; } } while (0)
#define GET(p) *(p)
int beside(int *_Unchecked p) { int r; BESIDE(p, r); return r; } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int beside_field(struct s *_Unchecked p) { int r; BESIDE_FIELD(p, r); return r; } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int inside(struct s *_Unchecked p) { int r; INSIDE(p, r); return r; }
int from_macro(int *_Unchecked p) { int r; __unsafe { r = GET(p); } return r; }
