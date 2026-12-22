// A macro's '__unsafe' block covers the '_Unchecked' accesses in it. One
// outside the block turns that off, since ClangIR gives both one location, but
// not one in code that never runs.
// REQUIRES: system-darwin
// RUN: %clang -std=c2y -fsafe-c -fsyntax-only -Xclang -verify -Xclang -verify-ignore-unexpected=note %s
struct box { int *_Unchecked p; };
#define READ(s, q, dead) ({ int _v = 0; dead; __unsafe { _v = *(s)->p; } _v; })
int branch(struct box *s, struct box *q) { return READ(s, q, if (0) _v = *(q)->p); }
int other(struct box *s, struct box *q) { return READ(s, q, if (1) _v = 1; else _v = *(q)->p); }
int ternary(struct box *s, struct box *q) { return READ(s, q, _v = 0 ? *(q)->p : 1); }
int size(struct box *s, struct box *q) { return READ(s, q, _v = sizeof(*(q)->p)); }
int type(struct box *s, struct box *q) { return READ(s, q, typeof(*(q)->p) t = 1; _v = t); }
// These run.
int live(struct box *s, struct box *q) { return READ(s, q, _v = *(q)->p); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int taken(struct box *s, struct box *q) { return READ(s, q, if (1) _v = *(q)->p); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int maybe(struct box *s, struct box *q, int c) { return READ(s, q, if (c) _v = *(q)->p); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int jumped(struct box *s, struct box *q) { return READ(s, q, goto in; if (0) { in: _v = *(q)->p; }); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int declared(struct box *s, struct box *q) { return READ(s, q, if (int t = *(q)->p; 0) _v = t); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
int comma(struct box *s, struct box *q) { return READ(s, q, if ((_v = *(q)->p, 0)) _v = 1); } // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
