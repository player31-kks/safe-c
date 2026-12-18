-- Pool rules H1-H5: for each rule, a program the checker accepts with that rule off and that reaches a
-- dangling access (or a freed object read, or an out-of-bounds index); then idioms the full rules accept.
-- All checked by evaluation in the kernel.
import SafeC.PoolSound

namespace SafeC.Pool

open Stmt

def seqs : List Stmt → Stmt
  | [] => .skip
  | [s] => s
  | s :: ss => .seq s (seqs ss)

def ok (R : Rules) (P : List Fn) (s : Stmt) : Bool := checkProg R P s

def ubOf (o : Out) : Option UB :=
  match o with
  | .ub k => some k
  | _ => none

/-! Locals in `main`: 0 and 1 are pools, 2.. are pointers. Field 0 is the
count; fields 1.. are pointer fields. -/

/-! ## H1: only the owner ends a pool, and ending it ends its pointers -/

/-- `void f(pool *p) { pool_destroy(p); }`, then
`pool *_Owned p = pool_create(); T *x = pool_alloc(p); f(p); x->next;` -/
def fDestroy : Fn := ⟨1, [], destroy 0, 0, .void⟩
def cBorDestroy : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, call 9 0 [0] [], load 3 2 1]
theorem need_ownerOnly :
    ok { Rules.full with ownerOnly := false } [fDestroy] cBorDestroy = true ∧
    ubOf (run [fDestroy] cBorDestroy) = some .dangling ∧ ok Rules.full [fDestroy] cBorDestroy = false := by
  decide

/-- The same through `pool_reset(p)` in the callee. -/
def fReset : Fn := ⟨1, [], reset 0, 0, .void⟩
theorem need_ownerOnly_reset :
    ok { Rules.full with ownerOnly := false } [fReset] cBorDestroy = true ∧
    ubOf (run [fReset] cBorDestroy) = some .dangling ∧ ok Rules.full [fReset] cBorDestroy = false := by
  decide

/-- `pool *_Owned q = p;` makes a second owner: pointers allocated through
`q` are tagged `q`, and destroying `p` does not end them. -/
def cTwoOwners : Stmt := seqs [create 0, copy 1 0, alloc 2 (.pv 1) 0, destroy 0, load 3 2 1]
theorem need_unique :
    ok { Rules.full with unique := false } [] cTwoOwners = true ∧
    ubOf (run [] cTwoOwners) = some .dangling ∧ ok Rules.full [] cTwoOwners = false := by
  decide

/-- `x = pool_alloc(p); pool_destroy(p); x->next;` -/
def cEnd : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, destroy 0, load 3 2 1]
theorem need_endKills :
    ok { Rules.full with endKills := false } [] cEnd = true ∧
    ubOf (run [] cEnd) = some .dangling ∧ ok Rules.full [] cEnd = false := by
  decide

/-- `x = pool_alloc(p); pool_reset(p); x->next;` -/
def cEndReset : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, reset 0, load 3 2 1]
theorem need_endKills_reset :
    ok { Rules.full with endKills := false } [] cEndReset = true ∧
    ubOf (run [] cEndReset) = some .dangling ∧ ok Rules.full [] cEndReset = false := by
  decide

/-! ## H2: stores and arguments keep the pool tag -/

/-- `x->next = y` with `x` in `p` and `y` in `q`; destroy `q`; `x->next->next`. -/
def cCross : Stmt :=
  seqs [create 0, create 1, alloc 2 (.pv 0) 0, alloc 3 (.pv 1) 0, store 2 1 3, destroy 1, load 4 2 1, load 5 4 1]
theorem need_storeTag :
    ok { Rules.full with storeTag := false } [] cCross = true ∧
    ubOf (run [] cCross) = some .dangling ∧ ok Rules.full [] cCross = false := by
  decide

/-- `void link(pool *p, T *_In_pool_of(p) a, T *_In_pool_of(p) b) { a->next = b; }`
called as `link(p, x, y)` with `y` in another pool `q`. -/
def fLink : Fn := ⟨1, [0, 0], store 1 1 2, 0, .void⟩
def cArg : Stmt :=
  seqs [create 0, create 1, alloc 2 (.pv 0) 0, alloc 3 (.pv 1) 0, call 9 0 [0] [2, 3], destroy 1,
        load 4 2 1, load 5 4 1]
theorem need_argTag :
    ok { Rules.full with argTag := false } [fLink] cArg = true ∧
    ubOf (run [fLink] cArg) = some .dangling ∧ ok Rules.full [fLink] cArg = false := by
  decide

/-- `void set(T *b, T *_In_pool_of(b) x) { b->next = x; }`: `x` is in `b`'s pool, with no pool
handle passed (in the model `b` is a block of a pool parameter the C code never names). Called as
`set(x, y)` with `y` in another pool `q`; destroy `q`; `x->next->next`. -/
def fSame : Fn := ⟨1, [0, 1], store 1 1 2, 0, .void⟩
theorem need_sameTag :
    ok { Rules.full with sameTag := false } [fSame] cArg = true ∧
    ubOf (run [fSame] cArg) = some .dangling ∧ ok Rules.full [fSame] cArg = false := by
  decide

/-- A tag that names no parameter, or a cycle of tags (`a` in `b`'s pool and `b` in `a`'s), has
no pool to end at and is refused. -/
def fPastEnd : Fn := ⟨1, [0, 5], skip, 0, .void⟩
def fCycle : Fn := ⟨1, [2, 1], skip, 0, .void⟩
theorem same_needs_root :
    chkFn Rules.full [fPastEnd] fPastEnd = false ∧ chkFn Rules.full [fCycle] fCycle = false := by
  decide

/-! ## H3: a tagged pointer leaves only through a result tagged with a pool parameter -/

/-- `T *_In_pool_of(p) f(pool *p) { pool *_Owned q = pool_create(); T *x = pool_alloc(q);
pool_destroy(q); return x; }`: the result is in the callee's own pool. -/
def fEscape : Fn := ⟨1, [], seqs [create 1, alloc 2 (.pv 1) 0, copy 3 2, destroy 1], 3, .pool 0⟩
def cEscape : Stmt := seqs [create 0, call 2 0 [0] [], load 3 2 1]
theorem need_resTag :
    ok { Rules.full with resTag := false } [fEscape] cEscape = true ∧
    ubOf (run [fEscape] cEscape) = some .dangling ∧ ok Rules.full [fEscape] cEscape = false := by
  decide

/-- `g = x` for a global `g`, destroy the pool, then `g->next`. -/
def cGlobal : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, gstore 0 2, destroy 0, gload 3 0, load 4 3 1]
theorem need_noGlobal :
    ok { Rules.full with noGlobal := false } [] cGlobal = true ∧
    ubOf (run [] cGlobal) = some .dangling ∧ ok Rules.full [] cGlobal = false := by
  decide

/-! ## H4: pool blocks own nothing

With an owning field, two mutable pointers to one block are a use after free:
`free(a->buf)` marks `a->buf` moved, but `b->buf` is the same field under
another name. This is exactly the case Safe C's exclusivity rule exists for.
With H4 the case cannot be written, so pool pointers need no exclusivity
(`pool_alias_sound` in PoolSound.lean). -/

/-- `void h(pool *p, T *_In_pool_of(p) a, T *_In_pool_of(p) b) { free(a->obj); *b->obj; }`
called as `h(p, x, x)`. -/
def fAlias : Fn := ⟨1, [0, 0], seqs [freeObj 1 1, readObj 2 1], 0, .void⟩
def cAlias : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, newObj 2 1, call 9 0 [0] [2, 2]]
theorem need_scalarFields :
    ok { Rules.full with scalarFields := false } [fAlias] cAlias = true ∧
    ubOf (run [fAlias] cAlias) = some .objFreed ∧ ok Rules.full [fAlias] cAlias = false := by
  decide

/-- The same freed through one alias and freed again through the other. -/
def fAlias2 : Fn := ⟨1, [0, 0], seqs [freeObj 1 1, freeObj 2 1], 0, .void⟩
theorem need_scalarFields_double :
    ok { Rules.full with scalarFields := false } [fAlias2] cAlias = true ∧
    ubOf (run [fAlias2] cAlias) = some .objFreed ∧ ok Rules.full [fAlias2] cAlias = false := by
  decide

/-! ## H4: a `_Static` field takes only `_Static` pointers

A `_Static` field is read as a pointer that never dies, so what is stored in it
must be one: a literal, a global, or config memory that outlives every pool.
The accepted idiom is `cStatic` below. -/

/-- `x->conf = y` with `y` in another pool `q`; destroy `q`; `c = x->conf; c->next`. -/
def cStaticOther : Stmt :=
  seqs [create 0, create 1, alloc 2 (.pv 0) 0, alloc 3 (.pv 1) 0, sstore 2 1 3, destroy 1, sload 4 2 1, load 5 4 1]
theorem need_staticField :
    ok { Rules.full with staticField := false } [] cStaticOther = true ∧
    ubOf (run [] cStaticOther) = some .dangling ∧ ok Rules.full [] cStaticOther = false := by
  decide

/-- The same pool is no better: `x->conf = x`, `c = x->conf`, reset the pool, `c->next`.
The load gave `c` the static tag, so the reset does not end it. -/
def cStaticSame : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, sstore 2 1 2, sload 3 2 1, reset 0, load 4 3 1]
theorem need_staticField_same :
    ok { Rules.full with staticField := false } [] cStaticSame = true ∧
    ubOf (run [] cStaticSame) = some .dangling ∧ ok Rules.full [] cStaticSame = false := by
  decide

/-! ## H4 on C types: numbers only means at every depth

A nested struct checked one level down can hide a pointer: `struct { int n;
struct { char *p; } in; }` passes, and its layout has an owning slot, which is
the owning field `need_scalarFields` turns into a use after free. -/

def tHidden : CTy := .strct [.num, .strct [.owned]]
theorem need_numbersOnly_deep :
    tHidden.numbersOneLevel = true ∧ Slot.owned ∈ tHidden.slots ∧ tHidden.numbersOnly = false ∧
    tHidden.poolOk = false := by
  decide

/-- An array of numbers next to a pointer is not numbers only. -/
def tMixed : CTy := .strct [.arr .num 4, .owned]
theorem need_numbersOnly_mixed : tMixed.numbersOnly = false ∧ Slot.owned ∈ tMixed.slots := by decide

/-- nginx mp4: `ngx_mp4_stsc_entry_t` (three `u_char[4]`) and an `elst` atom of arrays,
nested in a pool struct next to `_In_pool` and `_Static` pointers. -/
def tStsc : CTy := .strct [.arr .num 4, .arr .num 4, .arr .num 4]
def tTrak : CTy := .strct [.num, .inPool, .stat, tStsc, .strct [.arr .num 4, .arr (.arr .num 8) 2]]
theorem mp4_layout : tStsc.numbersOnly = true ∧ tTrak.poolOk = true ∧ Slot.owned ∉ tTrak.slots :=
  ⟨by decide, by decide, tTrak.poolOk_slots (by decide)⟩

/-! ## Casts: a block's bytes seen as a numbers-only struct

`(T *)bytes` borrows from the bytes' pool and reads only numbers. Each half of
that rule has a counterexample. Two C conditions are not modeled: no field of
`T` has a representation that is not a value (`bool`, an enum), and `T` needs
no alignment the bytes lack. The model's numbers have no invalid patterns and
no alignment; the checker keeps both, and lit tests show them. -/

/-- `struct { u32 n; T *_In_pool next; }` read from bytes: the bytes `2` are
block 1's address, and block 1's pool was destroyed. A pointer forged from
bytes is a use after free. -/
def tForge : CTy := .strct [.num, .inPool]
def cForge : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, create 1, alloc 3 (.pv 1) 0, destroy 1,
        const 4 2, store 2 1 4, vload 5 2 tForge 1, load 6 5 1, destroy 0]
theorem need_viewNumbers :
    ok { Rules.full with viewNumbers := false } [] cForge = true ∧
    ubOf (run [] cForge) = some .dangling ∧ ok Rules.full [] cForge = false := by
  decide

/-- The view taken as an owner: `h = (hdr *)x; free(h); x->next`. -/
def tHdr : CTy := .strct [.arr .num 4, .arr .num 4]
def cViewOwner : Stmt := seqs [create 0, alloc 2 (.pv 0) 0, view 3 2 tHdr, free 3, load 4 2 1]
theorem need_viewBorrows :
    ok { Rules.full with viewBorrows := false } [] cViewOwner = true ∧
    ubOf (run [] cViewOwner) = some .dangling ∧ ok Rules.full [] cViewOwner = false := by
  decide

/-- A view of a pointer struct is refused even when only its number slot is read. -/
theorem view_ptr_refused :
    ok Rules.full [] (seqs [create 0, alloc 2 (.pv 0) 0, view 3 2 tForge, destroy 0]) = false := by
  decide

/-! ## H5: the count does not grow -/

/-- `x = pool_alloc(p, T, 2); x->n = 100; x->buf[50];` -/
def cCount : Stmt := seqs [create 0, alloc 2 (.pv 0) 2, const 3 100, store 2 0 3, idx 2 50]
theorem need_countFixed :
    ok { Rules.full with countFixed := false } [] cCount = true ∧
    ubOf (run [] cCount) = some .oob ∧ ok Rules.full [] cCount = false := by
  decide

/-! ## Idioms the full rules accept (and that run without UB) -/

def noUB (o : Out) : Bool := (ubOf o).isNone

/-- A cycle, a back-pointer and a shared node in one pool, a reset, and
allocation after the reset. -/
def cCycle : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, alloc 3 (.pv 0) 0, store 2 1 3, store 3 1 2, store 3 2 2,
        alloc 4 (.pv 0) 0, store 2 2 4, store 3 3 4, load 5 2 1, load 6 5 1, store 6 1 6,
        reset 0, alloc 2 (.pv 0) 0, load 7 2 1, destroy 0]
theorem cycle_ok : ok Rules.full [] cCycle = true ∧ noUB (run [] cCycle) = true := by decide

/-- `T *_In_pool_of(p) push(pool *p, T *_In_pool_of(p) head) { T *n = pool_alloc(p); n->next = head; head->prev = n; return n; }` -/
def fPush : Fn := ⟨1, [0], seqs [alloc 2 (.pv 0) 0, store 2 1 1, store 1 2 2], 2, .pool 0⟩
def cPush : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, call 3 0 [0] [2], call 4 0 [0] [3], load 5 4 1, load 6 5 1, destroy 0]
theorem push_ok : ok Rules.full [fPush] cPush = true ∧ noUB (run [fPush] cPush) = true := by decide

/-- The checked shrink: `x->n = 1` on a block of count 2, then `x->buf[0]`. -/
def cShrink : Stmt := seqs [create 0, alloc 2 (.pv 0) 2, shrink 2 1, idx 2 0, destroy 0]
theorem shrink_ok : ok Rules.full [] cShrink = true ∧ noUB (run [] cShrink) = true := by decide

/-- Config memory in a request: `c` is static (allocated in pool 0), stored in a
block of pool `p` and read back after `p` is destroyed. -/
def cStatic : Stmt :=
  seqs [create 0, alloc 3 .stat 0, alloc 2 (.pv 0) 0, sstore 2 1 3, sload 4 2 1, destroy 0, load 5 4 1]
theorem static_ok : ok Rules.full [] cStatic = true ∧ noUB (run [] cStatic) = true := by decide

/-- nginx mp4: an atom header seen through `(ngx_mp4_atom_header_t *) p`, a number written
through the view and read back through another, the view passed with its source to a helper
(same pool), and the pool destroyed. -/
def fViewHelper : Fn := ⟨1, [0, 0], seqs [view 3 1 tHdr, const 4 9, store 3 1 4, vload 5 2 tHdr 1], 0, .void⟩
def cView : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, view 3 2 tHdr, const 4 7, store 3 1 4, vload 5 2 tHdr 1,
        call 9 0 [0] [3, 2], destroy 0]
theorem view_ok : ok Rules.full [fViewHelper] cView = true ∧ noUB (run [fViewHelper] cView) = true := by decide

/-- nginx mp4: `void chain(T *f, T *_In_pool_of(f) t, T *_In_pool_of(t) b) { t->next = b;
f->next = b; }`, a chain of blocks of one pool with no pool handle, called with three blocks of
`p`, and the pool destroyed. -/
def fChain : Fn := ⟨1, [0, 1, 2], seqs [store 2 1 3, store 1 1 3, load 4 1 1, load 5 4 1], 0, .void⟩
def cChain : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, alloc 3 (.pv 0) 0, alloc 4 (.pv 0) 0, call 9 0 [0] [2, 3, 4],
        load 5 2 1, load 6 5 1, destroy 0]
theorem chain_ok : ok Rules.full [fChain] cChain = true ∧ noUB (run [fChain] cChain) = true := by decide

/-- `T *_In_pool_of(f) cur_of(T *f) { return f->cur; }` and `f->cur->next`: a block-tagged result
read from an `_In_pool` field of the untagged block `f`. The model gives `f` the pool parameter its
block is in, the load tags the value with `f`'s tag, and the result tag names that pool. With `f`
and `g` in two pools, `g->cur` is refused for a result in `f`'s pool. -/
def fCurOf : Fn := ⟨1, [0], load 2 1 1, 2, .pool 0⟩
def fNextOf : Fn := ⟨1, [0], seqs [load 2 1 1, load 3 2 1], 3, .pool 0⟩
def fOtherCur : Fn := ⟨2, [0, 1], load 4 3 1, 4, .pool 0⟩
def cCurOf : Stmt :=
  seqs [create 0, alloc 2 (.pv 0) 0, alloc 3 (.pv 0) 0, store 2 1 3, store 3 1 3,
        call 4 0 [0] [2], call 5 1 [0] [2], load 6 4 1, load 7 5 1, destroy 0]
theorem cur_of_ok : ok Rules.full [fCurOf, fNextOf] cCurOf = true ∧
    noUB (run [fCurOf, fNextOf] cCurOf) = true ∧ chkFn Rules.full [fOtherCur] fOtherCur = false := by
  decide

end SafeC.Pool
