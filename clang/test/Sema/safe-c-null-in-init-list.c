// Null written into an array of nonnull pointers, or into a nonnull field,
// stops the program when it is read, so it is an error where it is written.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -verify %s
#define NULL ((void *)0)
int f(void);
struct s { const char *_Static name; int v; };
struct arr { const char *_Static names[2]; };
struct nullable { const char *_Static _Nullable name; int v; };

static const char *const ended[] = {"a", "b", NULL}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements '_Nullable'}}
static const char *const zero[] = {"a", 0};          // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static const char *_Nonnull const marked[] = {NULL}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static const char *const at[3] = {[2] = NULL, [0] = "a"}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static const char *const two[2][2] = {{"a", "b"}, {"c", NULL}}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static int (*const calls[])(void) = {f, NULL}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static const char *const short_list[3] = {"a", "b"}; // expected-error {{elements left out of this list are null, in an array of nonnull pointers}} expected-note {{mark the elements}}
static const char *const all_zero[2] = {0}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}

static const struct s one = {NULL, 1};             // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}
static const struct s named = {.v = 1, .name = 0}; // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}
static const struct s table[] = {{"a", 1}, {NULL, 0}}; // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}
static const struct arr inside = {{"a", NULL}}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}

static const char *const all_zeros[2] = {0, 0}; // expected-error {{null in an array of nonnull pointers}} expected-note {{mark the elements}}
static const struct s not_all_zeros = {0, 1}; // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}

int use(const struct s *p);
int local(void) {
  struct s t = {NULL, 1}; // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}
  return use(&t) + use(&(struct s){NULL, 1}); // expected-error {{initializing nonnull member 'name' with null}} expected-note {{remove '_Nonnull'}}
}

// Accepted: null is allowed there, or the place may be filled in later.
static const char *_Nullable const may_end[] = {"a", NULL};
static const char *_Nullable const may_short[3] = {"a"};
static const char *const full[2] = {"a", "b"};
static const struct nullable may_table[] = {{"a", 1}, {NULL, 0}};
int accepted(void) {
  struct s t = {0};
  struct s zeros = {0, 0};
  struct { int n; struct s in; } nested = {0, {0, 0}};
  (void)zeros, (void)nested;
  const char *names[2] = {0};
  const char *some[2] = {"a"};
  t.name = "x";
  names[0] = names[1] = some[1] = "y";
  return use(&t);
}
