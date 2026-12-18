// Messages from a jsmn/inih port report (issue 8): each says what to write.
// The borrow case is its own file: the ownership checker runs only on files
// without type errors.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/borrow.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/void.c

//--- borrow.c
struct state { unsigned next; };
int *_Nullable alloc_item(struct state *s, int *__counted_by(n) arr, unsigned n) {
  if (s->next >= n) return 0;
  return &arr[s->next++]; // expected-error {{put the parameter it borrows from first, or return an index into it}}
}

//--- void.c
typedef int (*cb_t)(void *user);
int run(cb_t cb, void *user) { return cb(user); }
struct cfg { int v; };
// The note no longer suggests __attribute__((callback)) as clang's did; run
// is not declared with it, so the callback form (safe-c-callback-user.c) does
// not apply.
int my_cb(void *user) {
  struct cfg *c = (struct cfg *)user; // expected-error {{converting 'void *__single' to 'struct cfg *' can treat memory as the wrong type}} \
                                      // expected-note {{keep the typed pointer instead of 'void *', or convert in a small function marked '__unsafe' that does only the cast}}
  return c->v;
}

struct configuration { const char *name; int v; };
int use(void) {
  struct configuration c = {"x", 1};
  return run(my_cb, &c); // expected-error {{'struct configuration' holds pointers, and passing it as 'void *' lets 'run' write any bytes into it}}
}
// expected-note@* {{above stopped the ownership check}}
