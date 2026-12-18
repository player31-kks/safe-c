# Pools: memory safety for arena code, checked at compile time

C programs like nginx allocate from pools: many blocks, freed together when the pool is destroyed. Blocks point at each
other freely, cycles included. Safe C checks this with two marks on declarations, not on allocation sites:

- `_In_pool` on a struct field: it points into the pool the struct itself is in.
- `_In_pool_of(p)` on a parameter or result: it points into the pool `p` (or into the pool that block `p` is in).

The allocator stays untyped (`pool_alloc(p, n)`), and there is no GC and no run-time check. The compiler proves:

1. no pointer is used after its pool is destroyed;
2. no block stores a pointer into a different pool, which could be destroyed first;
3. no block is freed on its own, since other blocks may still point at it.

The rules are modeled in Lean in [safe-c-lean](../../../../safe-c-lean/SafeC) (`pool_sound`, `pool_alias_sound`).

## A cyclic list

[ring.c](ring.c) is a circular doubly linked list of tasks in one pool:

```c
struct task {
  int id;
  struct task *_Nullable _In_pool next;
  struct task *_Nullable _In_pool prev;
};

static struct task *_Nullable _In_pool_of(p) insert_after(struct pool *p,
                                                         struct task *_In_pool_of(p) at, int id);
static void unlink_task(struct pool *p, struct task *_In_pool_of(p) t);
```

`main` builds a ring of five tasks, unlinks one, and destroys the pool, which frees the whole ring at once (null
checks left out here; ring.c has them):

```c
int main(void) {
  struct pool *_Owned _Nullable p = pool_create();
  struct task *_Nullable head = pool_alloc(p, sizeof *head);
  head->id = 0;
  head->next = head;  // a ring of one: the node points at itself
  head->prev = head;

  struct task *_Nullable at = head;
  for (int id = 1; at && id <= 4; id++)
    at = insert_after(p, at, id);
  print_ring(head, 10);  // twice around: 0 1 2 3 4 0 1 2 3 4

  unlink_task(p, head->next->next);
  print_ring(head, 8);   // 0 1 3 4 0 1 3 4

  pool_destroy(p);       // every task, the whole ring, freed at once
}
```

ring.c compiles as written with `safecc`. It also has three common mistakes, each turned on with `-DBUG=N` in place of the last
line. Plain C compiles all three, and ASan catches them only if a run happens to reach them. Safe C refuses each at
compile time.

**1. Use after free: reading the ring after its pool is gone.**

```c
pool_destroy(p);
print_ring(head, 5);
```

```text
ring.c:144:3: error: 'head' is passed to 'print_ring' after it was passed to 'pool_destroy' on line 143
```

**2. A pointer into a shorter-lived pool.** A task from a scratch pool is linked into the ring. When `scratch` is
destroyed, the ring still points at it.

```c
struct pool *_Owned _Nullable scratch = pool_create();
struct task *_Nullable tmp = pool_alloc(scratch, sizeof *tmp);
head->next = tmp;
pool_destroy(scratch);
print_ring(head, 5);
```

```text
ring.c:152:7: error: 'tmp' is in the pool 'scratch', but the struct holding 'next' is in the pool 'p'; the pool 'scratch' may be freed first and leave 'next' pointing at freed memory; allocate it from the struct's pool
```

**3. Freeing one node.** The other tasks' `next` and `prev` still point at it.

```c
free(head);
```

```text
ring.c:159:3: error: freed: this is a block of a pool, and other blocks may still point at it; a pool's blocks are freed together, by destroying the pool
```

## nginx

nginx's mp4 module (4,500 lines) compiles with these checks on, and serves the same bytes as stock nginx on all 55
test fetches (each test file at several start and end times). The port changed declarations (marks on the module's structs and helpers, and restatements of three nginx
structs) and moved what the checker can't follow into small `__unsafe` helpers: nginx's variadic logging, and opening
a file whose name and log live outside the request pool.

## Other files

- [pool.h](pool.h): the pool API the examples use.
- [demo.c](demo.c): a tree in a pool, built by helper functions.
- [keepalive.c](keepalive.c) and [keepalive-bad.c](keepalive-bad.c): a connection pool and a request pool, and a
  pointer from the request pool kept past the request.
