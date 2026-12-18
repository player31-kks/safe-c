// '_In_pool_of(p)' on a parameter or a result: a pointer into the pool of
// parameter 'p'. Helpers take the pool handle and blocks of it together, and
// build trees, lists and graphs with cycles from plain pointers.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define NULL ((void *)0)
typedef unsigned long size_t;
// A pool that owns memory of its own: borrowing it may change what it owns,
// but never ends a block (H1: only its owner destroys or resets it).
struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

// A tree with parent pointers.
struct node {
  int value;
  struct node *_Nullable _In_pool parent;
  struct node *_Nullable _In_pool first_child;
  struct node *_Nullable _In_pool next_sibling;
};

static void add_child(struct pool *p, struct node *_In_pool_of(p) parent) {
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (n) {
    n->parent = parent;
    n->next_sibling = parent->first_child;
    parent->first_child = n;
  }
}

static struct node *_Nullable _In_pool_of(p) new_child(struct pool *p, struct node *_In_pool_of(p) parent, int v) {
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (!n)
    return NULL;
  n->value = v;
  n->parent = parent;
  n->next_sibling = parent->first_child;
  parent->first_child = n;
  return n;
}

static int depth(struct node *n) {
  int d = 0;
  for (struct node *_Nullable c = n->parent; c; c = c->parent)
    d++;
  return d;
}

int tree(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct node *_Nullable root = pool_alloc(p, sizeof *root);
  int d = 0;
  if (root) {
    add_child(p, root);
    add_child(p, root);
    struct node *_Nullable c = new_child(p, root, 3);
    if (c) {
      struct node *_Nullable g = new_child(p, c, 4);
      add_child(p, c);
      if (g)
        d = depth(g) + root->value;
    }
  }
  pool_destroy(p);
  return d;
}

// A helper's result passed on to another helper, through a pool parameter.
static struct node *_Nullable _In_pool_of(p) chain(struct pool *p, struct node *_In_pool_of(p) at) {
  struct node *_Nullable c = new_child(p, at, 1);
  if (!c)
    return NULL;
  return new_child(p, c, 2);
}

// A doubly linked list: insert after, and unlink.
struct link {
  int key;
  struct link *_Nullable _In_pool prev;
  struct link *_Nullable _In_pool next;
};

static void insert_after(struct pool *p, struct link *_In_pool_of(p) at, struct link *_In_pool_of(p) n) {
  struct link *_Nullable after = at->next;
  n->prev = at;
  n->next = after;
  at->next = n;
  if (after)
    after->prev = n;
}

static void unlink3(struct pool *p, struct link *_In_pool_of(p) a, struct link *_In_pool_of(p) b,
                    struct link *_In_pool_of(p) c) {
  // a <-> b <-> c becomes a <-> c.
  a->next = c;
  c->prev = a;
  b->prev = NULL;
  b->next = NULL;
}

int list(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct link *_Nullable a = pool_alloc(p, sizeof *a);
  struct link *_Nullable b = pool_alloc(p, sizeof *b);
  struct link *_Nullable c = pool_alloc(p, sizeof *c);
  int k = 0;
  if (a && b && c) {
    insert_after(p, a, c);
    insert_after(p, a, b);
    unlink3(p, a, b, c);
    for (struct link *_Nullable l = a; l; l = l->next)
      k += l->key;
  }
  pool_destroy(p);
  return k;
}

// A graph with cycles: each vertex points at two others, itself included.
struct vertex {
  int id;
  struct vertex *_Nullable _In_pool left;
  struct vertex *_Nullable _In_pool right;
};

static void connect(struct pool *p, struct vertex *_In_pool_of(p) from, struct vertex *_In_pool_of(p) l,
                    struct vertex *_In_pool_of(p) r) {
  from->left = l;
  from->right = r;
}

static struct vertex *_Nullable _In_pool_of(p) vertex(struct pool *p, int id) {
  struct vertex *_Nullable v = pool_alloc(p, sizeof *v);
  if (v)
    v->id = id;
  return v;
}

int graph(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct vertex *_Nullable x = vertex(p, 1);
  struct vertex *_Nullable y = vertex(p, 2);
  int sum = 0;
  if (x && y) {
    connect(p, x, y, x);
    connect(p, y, x, y);
    struct vertex *_Nullable v = x;
    for (int i = 0; i < 6 && v; i++) {
      sum += v->id;
      v = i % 2 ? v->left : v->right;
    }
  }
  pool_destroy(p);
  return sum;
}

// Through a pool owned by a struct: the blocks are in the pool 'h->p' owns.
struct holder { struct pool *_Owned _Nullable p; };
int held(struct holder *h) {
  if (!h->p)
    return 0;
  struct node *_Nullable root = pool_alloc(h->p, sizeof *root);
  if (!root)
    return 0;
  add_child(h->p, root);
  struct node *_Nullable c = new_child(h->p, root, 5);
  return c ? c->value : 0;
}
