// '++' and '--' of a count or a counted pointer, reached through a call or an
// index with side effects, crashed the compiler. They follow the rule of '+='.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -ferror-limit 0 -verify %s

struct view { int n; const char *_Static __counted_by(n) p; };
struct view *pick(struct view *v);

void add(struct view *v) { pick(v)->n += 1; } // expected-error {{a pointer and its count are set together, through a plain variable}} expected-error 0+ {{}} expected-note 0+ {{}}
void post(struct view *v) { pick(v)->n++; } // expected-error {{a pointer and its count are set together, through a plain variable}} expected-error 0+ {{}} expected-note 0+ {{}}
void pre(struct view *v) { --pick(v)->n; } // expected-error {{a pointer and its count are set together, through a plain variable}} expected-error 0+ {{}} expected-note 0+ {{}}
void both(struct view *v) {
  pick(v)->p++; // expected-error {{a pointer and its count are set together, through a plain variable}} expected-error 0+ {{}} expected-note 0+ {{}}
  pick(v)->n--; // expected-error {{a pointer and its count are set together, through a plain variable}} expected-error 0+ {{}} expected-note 0+ {{}}
}
void at(struct view *__counted_by(4) v, int i) { v[i++].n--; } // expected-error 1+ {{}} expected-note 0+ {{}}

// Through a plain variable both forms are allowed.
void step(struct view *v) {
  v->p++;
  v->n--;
}
