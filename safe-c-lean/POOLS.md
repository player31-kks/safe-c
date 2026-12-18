# Typed pools

A model of typed pools (regions) for Safe C, built before any checker code.
Objects that die together live in one pool and point at each other with plain
pointers: cycles, back-pointers, shared nodes. Stores are plain, and a helper
may take a pool and several mutable pointers into it at once. Nothing is
checked at run time except the count shrink in H5.

- `SafeC/Pool.lean`: syntax, semantics (a dangling pool access is UB), the
  rule switches and the checker.
- `SafeC/PoolSound.lean`: `pool_sound`, and `pool_alias_sound` for H4.
- `SafeC/PoolHoles.lean`: one program per rule, accepted with that rule off,
  that reaches UB in the kernel; then idioms the full rules accept.

## The machine

Each block records its pool and the pool's epoch when it was allocated.
`destroy` marks the pool dead, `reset` bumps its epoch, and a block is alive
while its pool is live and still in that epoch. Field 0 of a block is its
count, and `x->buf[i]` checks `i` against it. Pool 0 is the static pool that
globals point into. It never dies. Objects (`obj`) are non-pool heap memory,
and only the H4-off commands put them in a block.

Calls run the callee's body in a fresh frame: pool parameters are locals
`0 ..`, pointer parameters follow, and each is `_In_pool_of` one pool
parameter or one pointer parameter (a block, whose pool it shares). A chain
of such tags must end at a pool parameter (`Fn.root`); one that names no
parameter, or a cycle, is refused. The checker never requires arguments to be distinct.

## The theorem

```lean
theorem pool_sound (h : checkProg Rules.full P main = true) (n : Nat) (k : UB) :
    exec P n St.init main ≠ .ub k
```

So there is no load or store through a block of a dead or reset pool, no
freed object read through a pool block, no index past a buffer, and no use of
a dead pool. The invariant has three parts:

- Heap: a block's fields hold scalars or pointers to blocks of the same pool
  and epoch. Its `_Static` fields hold scalars or pointers into pool 0,
  as globals do. Destroying or resetting a pool therefore ends only blocks of that
  pool, and pointers into it come only from blocks that end with it.
- Frame: each pointer local tagged `p` points into the pool `p` holds, at its
  current epoch. Owned pools are distinct and are at least `base` (created in
  this frame). Borrowed ones are below `base`.
- A frame changes only the pools it created. That is why a caller's pointers
  survive any call.

`pool_alias_sound`: a helper with `m` parameters `_In_pool_of(p)` whose body
is any sequence of stores `a->f = b` and loads `a = b->f`, called with the same
pointer for every parameter, is accepted and never reaches UB.
`pool_alias_same_sound` is the same for a helper whose first pointer
parameter is a block and the other `m` are `_In_pool_of` it, as nginx's mp4
helpers take `mp4` and blocks of its pool.

## Each rule is needed

| Rule | Switch | Counterexample |
|---|---|---|
| H1 only the owner ends | `ownerOnly` | callee destroys (or resets) its borrowed pool, caller reads |
| H1 one owner | `unique` | `pool *_Owned q = p`, allocate through `q`, destroy `p` |
| H1 ending ends the tags | `endKills` | destroy (or reset) `p`, read through `x` |
| H2 store tag | `storeTag` | `x->next = y` across pools, destroy `y`'s pool |
| H2 argument tag | `argTag` | `link(p, x, y)` with `y` from another pool |
| H2 argument tag, block named | `sameTag` | `set(x, y)` with `set(T *b, T *_In_pool_of(b) y)`, `y` from another pool, stored into `x`, that pool destroyed |
| H3 result tag | `resTag` | callee returns a pointer into its own pool, then destroys it |
| H3 no globals | `noGlobal` | `g = x`, destroy, `g->next` |
| H4 no owning fields | `scalarFields` | `free(a->obj); *b->obj` through `h(p, x, x)` (also a double free) |
| H4 `_Static` fields | `staticField` | `x->conf = y` with `y` in a pool, end that pool, `x->conf->next` (also `y` in `x`'s own pool, after a reset) |
| H4 numbers at every depth | (types) | `struct { int n; struct { char *p; } in; }` passes a one-level check and lays out an owning slot |
| H5 count | `countFixed` | `x->n = 100; x->buf[50]` |
| Cast: numbers-only view | `viewNumbers` | `(struct { u32 n; T *_In_pool p; } *)bytes`: bytes read as a pointer into a destroyed pool |
| Cast: a view borrows | `viewBorrows` | `h = (hdr *)x` taken as an owner, `free(h)`, then `x->next` |

## Casts between bytes and numbers-only structs

`(T *)bytes` and `(u_char *)t` for a struct `T` of numbers at every depth
(`view`, `vload`). The view points into the same block, borrows from the same
pool as its source (same tag) and is never an owner; writes through it are
number stores into that block. `pool_sound` covers it, and
`pool_alias_sound` lets a helper's parameters view each other. Not modeled,
and kept by the checker: no `bool` or enum field (a pattern that is not a
value), alignment 1, and at least `sizeof(T)` bytes (checked by
-fbounds-safety when the cast is made, shown by a lit test that runs).

## Changes to the stated rules

- H1 is three rules: only the owner ends a pool, an owned handle is not
  copied, and ending a pool ends every pointer tagged with it. Each has its
  own counterexample.
- H1 also needs two smaller rules. A local that holds a pool handle is never
  assigned. At a merge of two paths, a pointer whose pool variable is not a
  live pool on both paths dies. No counterexample is given for either.
- H2 covers parameters: an argument for `_In_pool_of(p)` must be tagged with
  the pool passed for `p`. When `p` is a block (a pointer parameter), the
  argument is tagged as the argument for `p` is (`sameTag`); by induction on
  the chain it is then tagged with the pool its root names. In C a block
  parameter with no tag (`struct file *f`) is its own pool name; the model
  gives it a pool parameter the caller passes and the C code never names,
  which is the pool of the block the caller passes.
- H3 "into other pools' blocks" is the same check as H2. What is left in H3
  is the result tag and globals. If globals were blocks of the static pool,
  H2 would cover them too. The model keeps them as a separate check.
- A result `_In_pool_of(f)` with `f` an untagged block may be read from an
  `_In_pool` field of `f` (`return f->cur;`), or through more such fields
  (`f->cur->next`). This follows from H2 for fields: a block's `_In_pool`
  fields point into the pool the block is in, so a load tags the value with
  `f`'s tag, which is the pool parameter the model gives `f`, and that is
  the pool the result tag names. `cur_of_ok` in `PoolHoles.lean` checks it,
  and that `g->cur` for a block `g` of another pool is refused. The checker
  accepts only that exact shape: loads straight through the parameter `f`
  (which cannot be reassigned while a tag names it), with each store to the
  return slot such a load or null. A field read through a local copy of `f`
  is still refused.
- H4 has two more field kinds. A `_Static` field (`sload`/`sstore`, kept apart
  from the pool fields as a C field has one type) holds what a global may: a
  number, null or a pointer into pool 0. A value loaded from it is `_Static`, so
  it outlives the pool of the block it was read from. A nested struct counts
  slot by slot: `CTy.poolOk_slots` says every slot of an accepted field type is a
  number, `_In_pool` or `_Static` slot, and `CTy.numbersOnly_slots` that a
  numbers-only struct is numbers only. The checker refuses unions, `_Atomic`,
  arrays of `_Static` pointers and `_Static` pointers to structs that own memory.
- H5 weakest sound rule: the count may shrink but never grow. `shrink`
  traps unless `k <= x->n` and is in the theorem. Immutability is stronger
  than needed.

## Not modeled

- Threads.
- Moving an owner: passing `_Owned` pools to a callee, returning a pool, or
  storing a pool handle in a struct or a block.
- Loops (statements are `seq` and `if`). Recursion is fine.
- Freeing a single block. Pools only.
- Non-pool heap pointers in locals, and borrowed (non-owning) pointers to
  non-pool memory in blocks. Only owning fields are modeled.
- Bounds beyond H5: pointer arithmetic, pointers into the buffer that carry
  a cached bound, element contents.
- C types: fields are untyped, and loading an integer into a pointer local
  and then dereferencing it traps.
- Tags are by name. Two borrowed parameters that hold the same pool count as
  different pools, which rejects some safe code.
- C++, `__unsafe`, function pointers, allocation failure.
