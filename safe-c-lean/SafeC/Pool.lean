-- Typed pools (regions) for Safe C: syntax, semantics with dangling pool access as UB, the rule
-- switches H1-H5 and the checker. Soundness is in PoolSound.lean, the counterexamples in PoolHoles.lean.
namespace SafeC.Pool

/-! ## State

A pool is a region: blocks allocated in it die together when its owner
destroys or resets it. Pool 0 is the static pool (globals live there): it is
never destroyed or reset. A block records its pool and the pool's epoch at
allocation. `reset` bumps the epoch, so a block is alive exactly while its
pool is live and still in the epoch it was allocated in.

Field 0 of every block is its count (`__counted_by`), the number of
elements of the block's trailing buffer that code may index. `len` is the
real buffer length. Objects (`obj`) are non-pool heap memory with their own
`malloc`/`free`; only the H4-off commands put them in pool blocks. -/

inductive Val where
  | int (n : Nat)
  | null
  | ptr (b : Nat)
  | pool (i : Nat)
  | obj (o : Nat)
  deriving DecidableEq, Repr

structure PSt where
  live : Bool
  epoch : Nat
  deriving DecidableEq, Repr

structure Blk where
  pool : Nat
  epoch : Nat
  len : Nat
  fld : Nat → Val

instance : Inhabited Blk := ⟨⟨0, 0, 0, fun _ => .null⟩⟩

structure St where
  /-- Locals of the running function. -/
  ρ : Nat → Val
  /-- Global pointer variables. -/
  gl : Nat → Val
  pl : Nat → PSt
  /-- The id the next `pool_create` returns. -/
  np : Nat
  bk : Nat → Blk
  nb : Nat
  objs : Nat → Bool
  no : Nat
  /-- `_Static` fields, by block and field. They hold pointers to memory that is never freed
  (pool 0), so a C struct field has one kind: a `_Static` field is never also an `_In_pool` one. -/
  sf : Nat → Nat → Val

def upd {α : Type} (f : Nat → α) (x : Nat) (v : α) : Nat → α :=
  fun y => if y = x then v else f y

def St.setV (st : St) (x : Nat) (v : Val) : St := { st with ρ := upd st.ρ x v }

/-- Write field `f` of block `b`; the block's pool, epoch and length stay. -/
def St.setF (st : St) (b f : Nat) (v : Val) : St :=
  { st with bk := upd st.bk b { st.bk b with fld := upd (st.bk b).fld f v } }

/-- A new block in pool `i` with an `n`-element buffer and count `n`. -/
def St.newBlk (st : St) (i n : Nat) : St :=
  { st with bk := upd st.bk st.nb ⟨i, (st.pl i).epoch, n, fun f => if f = 0 then .int n else .null⟩,
            nb := st.nb + 1 }

def St.alive (st : St) (b : Nat) : Bool :=
  decide (b < st.nb) && (st.pl (st.bk b).pool).live && (st.pl (st.bk b).pool).epoch == (st.bk b).epoch

/-- Pool 0 is live; nothing else exists. -/
def St.init : St :=
  ⟨fun _ => .null, fun _ => .null, fun i => ⟨i == 0, 0⟩, 1, fun _ => default, 0, fun _ => false, 0, fun _ _ => .null⟩

inductive UB where
  /-- A load or store through a pointer to a block whose pool is dead, or was
  reset since the block was allocated. -/
  | dangling
  /-- A buffer index past the real length. -/
  | oob
  /-- A read or free of a freed non-pool object through a pool block. -/
  | objFreed
  /-- `alloc`, `destroy` or `reset` on a dead pool. -/
  | poolDead
  deriving DecidableEq, Repr

inductive Out where
  | ok (st : St)
  | trap
  | ub (k : UB)
  | outOfFuel

def Out.then (o : Out) (f : St → Out) : Out :=
  match o with
  | .ok st => f st
  | o => o

/-! ## C field types (H4)

The machine's fields are untyped. A C pool struct is laid out into them: a nested
struct or array inline, slot by slot. A number slot is an `int` field, an
`_In_pool` slot a `load`/`store` field, a `_Static` slot an `sload`/`sstore`
field. An owning slot is what `newObj`/`freeObj`/`readObj` model, which H4 must
keep out: so H4 has to look at every slot of the layout, not only the
top-level fields. -/

inductive CTy where
  /-- An integer, enum or floating type. -/
  | num
  | arr (e : CTy) (n : Nat)
  /-- A nested struct or union, laid out inline. -/
  | strct (fs : List CTy)
  /-- `T *_In_pool` -/
  | inPool
  /-- `T *_Static`: memory that is never freed (pool 0). -/
  | stat
  /-- Any other pointer, which something may free. -/
  | owned
  deriving Repr

inductive Slot where
  | num
  | inPool
  | stat
  | owned
  deriving DecidableEq, Repr

mutual
def CTy.slots : CTy → List Slot
  | .num => [.num]
  | .arr e n => (List.replicate n e.slots).flatten
  | .strct fs => slotsL fs
  | .inPool => [.inPool]
  | .stat => [.stat]
  | .owned => [.owned]
def slotsL : List CTy → List Slot
  | [] => []
  | f :: fs => f.slots ++ slotsL fs
end

-- Numbers only, at every depth: numbers, arrays of them, and structs
-- of them. (The checker also refuses unions here, which the model need not.)
mutual
def CTy.numbersOnly : CTy → Bool
  | .num => true
  | .arr e _ => e.numbersOnly
  | .strct fs => numbersOnlyL fs
  | _ => false
def numbersOnlyL : List CTy → Bool
  | [] => true
  | f :: fs => f.numbersOnly && numbersOnlyL fs
end

-- H4 on a field's type: numbers, `_In_pool` and `_Static` pointers, and structs
-- whose members are all such. The checker is stricter: a nested struct must have
-- an `_In_pool` field or be numbers only.
mutual
def CTy.poolOk : CTy → Bool
  | .num | .inPool | .stat => true
  | .arr e _ => e.poolOk
  | .strct fs => poolOkL fs
  | .owned => false
def poolOkL : List CTy → Bool
  | [] => true
  | f :: fs => f.poolOk && poolOkL fs
end

/-- Numbers only, looking one level down: the restriction dropped at depth. -/
def CTy.numbersOneLevel : CTy → Bool
  | .strct fs => fs.all fun
    | .num | .arr .num _ | .strct _ => true
    | _ => false
  | t => t.numbersOnly


/-! ## Syntax -/

/-- A static pool tag: the static pool, or the pool held by pool variable `p`
(an `_Owned` pool local or a pool parameter). -/
inductive Tag where
  | stat
  | pv (p : Nat)
  deriving DecidableEq, Repr

inductive Stmt where
  | skip
  | seq (a b : Stmt)
  /-- `if (c) a else b`, for a condition the checker does not look at. -/
  | branch (c : Bool) (a b : Stmt)
  /-- `pool *_Owned p = pool_create();` -/
  | create (p : Nat)
  | destroy (p : Nat)
  | reset (p : Nat)
  /-- `x = pool_alloc(p, T, n)` (`t = pv p`), or a static object (`t = stat`). -/
  | alloc (x : Nat) (t : Tag) (n : Nat)
  | const (x n : Nat)
  | copy (y x : Nat)
  /-- `y = x->f` -/
  | load (y x f : Nat)
  /-- `x->f = y` -/
  | store (x f y : Nat)
  /-- An access `x->buf[i]`, bounded by the count `x->n` (field 0). -/
  | idx (x i : Nat)
  /-- `x->n = k`, checked: traps unless `k <= x->n`. -/
  | shrink (x k : Nat)
  /-- `g = x` for a global `g`. -/
  | gstore (g x : Nat)
  | gload (y g : Nat)
  /-- `y = f(qs..., xs...)`: pool arguments `qs`, pointer arguments `xs`. -/
  | call (y f : Nat) (qs xs : List Nat)
  /-- `y = x->s` for a `_Static` field `s`. -/
  | sload (y x s : Nat)
  /-- `x->s = y` for a `_Static` field `s`. -/
  | sstore (x s y : Nat)
  /-- H4 off only: `x->f = malloc(...)`, an owning field. -/
  | newObj (x f : Nat)
  /-- H4 off only: `free(x->f)`. -/
  | freeObj (x f : Nat)
  /-- H4 off only: `*x->f`. -/
  | readObj (x f : Nat)
  /-- `y = (T *)x`: the bytes of `x`'s block seen as a struct `T` laid out as `vt`. Writes
  through `y` are the plain `store`s; bounds (`sizeof(T)` bytes) are checked at run time by
  -fbounds-safety and not modeled. -/
  | view (y x : Nat) (vt : CTy)
  /-- `y = ((T *)x)->f`: slot `f` of the layout `vt`, read from the bytes of field `f`. -/
  | vload (y x : Nat) (vt : CTy) (f : Nat)
  /-- `free(x)`: ends `x`'s block on its own. The model's only owners are pool handles, which
  `free` does not take (it traps), so the full rules never reach it with a block; it is here for
  a view taken as an owner (`viewBorrows`). -/
  | free (x : Nat)
  deriving Repr

inductive RTy where
  | void
  | int
  | stat
  /-- `_In_pool_of(i)`: in the pool of pool parameter `i`. -/
  | pool (i : Nat)
  deriving DecidableEq, Repr

/-- A function's pool parameters are its locals `0 .. npool-1` (borrowed
handles); its pointer parameters are `npool ..`, and `aps[k]` is the
parameter that pointer parameter `k` is `_In_pool_of`: a pool parameter
(`aps[k] < npool`), or a pointer parameter `j` (`aps[k] = npool + j`), a
block, whose pool `k` shares. `res` is the local returned. -/
structure Fn where
  npool : Nat
  aps : List Nat
  body : Stmt
  res : Nat
  rty : RTy

/-- Follow `_In_pool_of` names from parameter `a` through pointer parameters, at most `n` steps, to
a pool parameter. A name past the parameters, or a cycle, stays at a local `≥ npool`. -/
def Fn.rootF (fn : Fn) : Nat → Nat → Nat
  | 0, a => a
  | n + 1, a =>
    if a < fn.npool then a
    else if a - fn.npool < fn.aps.length then fn.rootF n (fn.aps.getD (a - fn.npool) 0) else a

/-- The pool parameter that pointer parameter `k` is in, through any chain of blocks. -/
def Fn.root (fn : Fn) (k : Nat) : Nat := fn.rootF fn.aps.length (fn.aps.getD k 0)

/-! ## Semantics -/

def poolOf (st : St) : Tag → Option Nat
  | .stat => some 0
  | .pv p =>
    match st.ρ p with
    | .pool i => some i
    | _ => none

/-- The callee's locals at entry. -/
def entry (fn : Fn) (ρ : Nat → Val) (qs xs : List Nat) : Nat → Val := fun v =>
  if v < fn.npool then ρ (qs.getD v 0)
  else if v < fn.npool + fn.aps.length then ρ (xs.getD (v - fn.npool) 0) else .null

/-- A field's bytes: null is 0 and block `b`'s address is `b + 1`. -/
def Val.bytes : Val → Nat
  | .int n => n
  | .null => 0
  | .ptr b => b + 1
  | .pool i => i
  | .obj o => o

/-- Bytes read as a slot: a number slot reads a number, a pointer slot an address. Any bytes
are a number; bytes read as a pointer forge one. -/
def ofBytes : Slot → Nat → Val
  | .num, n => .int n
  | _, 0 => .null
  | _, n + 1 => .ptr n

/-- Run `k` on block `b` if `x` points at a live block; a dead one is UB. -/
def withBlk (st : St) (x : Nat) (k : Nat → Out) : Out :=
  match st.ρ x with
  | .ptr b => if st.alive b then k b else .ub .dangling
  | _ => .trap

def exec (P : List Fn) : Nat → St → Stmt → Out
  | 0, _, _ => .outOfFuel
  | n + 1, st, s =>
    match s with
    | .skip => .ok st
    | .seq a b => (exec P n st a).then fun st' => exec P n st' b
    | .branch c a b => if c then exec P n st a else exec P n st b
    | .create p => .ok { st.setV p (.pool st.np) with pl := upd st.pl st.np ⟨true, 0⟩, np := st.np + 1 }
    | .destroy p =>
      match st.ρ p with
      | .pool i => if (st.pl i).live then .ok { st with pl := upd st.pl i ⟨false, (st.pl i).epoch⟩ }
                   else .ub .poolDead
      | _ => .trap
    | .reset p =>
      match st.ρ p with
      | .pool i => if (st.pl i).live then .ok { st with pl := upd st.pl i ⟨true, (st.pl i).epoch + 1⟩ }
                   else .ub .poolDead
      | _ => .trap
    | .alloc x t m =>
      match poolOf st t with
      | some i => if (st.pl i).live then .ok ((st.newBlk i m).setV x (.ptr st.nb)) else .ub .poolDead
      | none => .trap
    | .const x m => .ok (st.setV x (.int m))
    | .copy y x => .ok (st.setV y (st.ρ x))
    | .load y x f => withBlk st x fun b => .ok (st.setV y ((st.bk b).fld f))
    | .store x f y => withBlk st x fun b => .ok (st.setF b f (st.ρ y))
    | .idx x i => withBlk st x fun b =>
      match (st.bk b).fld 0 with
      | .int c => if i < c then (if i < (st.bk b).len then .ok st else .ub .oob) else .trap
      | _ => .trap
    | .shrink x k => withBlk st x fun b =>
      match (st.bk b).fld 0 with
      | .int c => if k ≤ c then .ok (st.setF b 0 (.int k)) else .trap
      | _ => .trap
    | .gstore g x => .ok { st with gl := upd st.gl g (st.ρ x) }
    | .gload y g => .ok (st.setV y (st.gl g))
    | .sload y x s => withBlk st x fun b => .ok (st.setV y (st.sf b s))
    | .sstore x s y => withBlk st x fun b => .ok { st with sf := upd st.sf b (upd (st.sf b) s (st.ρ y)) }
    | .call y f qs xs =>
      match P[f]? with
      | none => .trap
      | some fn => (exec P n { st with ρ := entry fn st.ρ qs xs } fn.body).then fun st' =>
          .ok { st' with ρ := upd st.ρ y (st'.ρ fn.res) }
    | .newObj x f => withBlk st x fun b =>
      .ok { st.setF b f (.obj st.no) with objs := upd st.objs st.no true, no := st.no + 1 }
    | .freeObj x f => withBlk st x fun b =>
      match (st.bk b).fld f with
      | .obj o => if st.objs o then .ok { st with objs := upd st.objs o false } else .ub .objFreed
      | _ => .trap
    | .readObj x f => withBlk st x fun b =>
      match (st.bk b).fld f with
      | .obj o => if st.objs o then .ok st else .ub .objFreed
      | _ => .trap
    | .view y x _ => .ok (st.setV y (st.ρ x))
    | .vload y x vt f => withBlk st x fun b =>
      .ok (st.setV y (ofBytes (vt.slots.getD f .num) ((st.bk b).fld f).bytes))
    | .free x =>
      match st.ρ x with
      -- A freed block's epoch moves past its pool's, so it is no longer alive.
      | .ptr b => if st.alive b then .ok { st with bk := upd st.bk b { st.bk b with epoch := (st.bk b).epoch + 1 } }
                  else .ub .dangling
      | _ => .trap

/-! ## Rule switches -/

structure Rules where
  /-- H1: only the owner destroys or resets a pool, not a borrowed handle. -/
  ownerOnly : Bool
  /-- H1: a pool has one owner; an owned handle is not copied. -/
  unique : Bool
  /-- H1: destroy and reset end every pointer tagged with the pool. -/
  endKills : Bool
  /-- H2: `x->f = y` needs `tag(y) = tag(x)`. -/
  storeTag : Bool
  /-- H2: an argument for an `_In_pool_of(p)` parameter is tagged with the pool passed for `p`. -/
  argTag : Bool
  /-- H3: the result is tagged with the pool parameter its type names. -/
  resTag : Bool
  /-- H3: a pool-tagged pointer is not stored in a global. -/
  noGlobal : Bool
  /-- H4: pool blocks hold only scalars and same-pool pointers (no owning fields). -/
  scalarFields : Bool
  /-- H5: the count field is never stored to after allocation (only the checked `shrink`). -/
  countFixed : Bool
  /-- H4: a `_Static` field takes only a `_Static` pointer, a number or null, never a pool pointer. -/
  staticField : Bool
  /-- Cast: a view of a block's bytes is of a numbers-only struct, so no pointer is read from bytes. -/
  viewNumbers : Bool
  /-- Cast: a view borrows from the same pool as its source, and is never an owner. -/
  viewBorrows : Bool
  /-- H2: an argument for a parameter `_In_pool_of(b)`, with `b` a pointer parameter (a block), is
  tagged with the pool of the argument passed for `b`. -/
  sameTag : Bool

def Rules.full : Rules := ⟨true, true, true, true, true, true, true, true, true, true, true, true, true⟩

/-! ## Checker

Per local, what it holds on every path here. -/

inductive Ty where
  | none
  | int
  /-- The `_Owned` handle of a live pool. -/
  | own
  /-- A borrowed handle of a live pool (a pool parameter). -/
  | bor
  /-- An int, null, or a pointer into the pool of tag `t`. -/
  | ptr (t : Tag)
  deriving DecidableEq, Repr

def Ty.isPool : Ty → Bool
  | .own | .bor => true
  | _ => false

/-- `mv` is used only by the H4-off commands: the owning fields `x->f` freed
through `x` and not yet refilled (a per-name move check, as for locals). -/
structure Ctx where
  ty : Nat → Ty
  mv : List (Nat × Nat)

def Ctx.set (A : Ctx) (x : Nat) (T : Ty) : Ctx := { A with ty := upd A.ty x T }

def Ctx.kill (A : Ctx) (p : Nat) : Ctx :=
  { A with ty := fun v => if A.ty v = .ptr (.pv p) then .none else A.ty v }

def Ctx.tagOk (A : Ctx) : Tag → Bool
  | .stat => true
  | .pv p => (A.ty p).isPool

def Ctx.mayEnd (A : Ctx) (R : Rules) (p : Nat) : Bool :=
  A.ty p == .own || (!R.ownerOnly && A.ty p == .bor)

def Ctx.endP (A : Ctx) (R : Rules) (p : Nat) : Ctx := if R.endKills then A.kill p else A

def Ty.meet (a b : Ty) : Ty := if a = b then a else .none

/-- Locals that disagree become `none`, and so does a pointer whose pool
variable is no longer a pool on the joined path. -/
def Ctx.join (A B : Ctx) : Ctx :=
  ⟨fun v =>
    match (A.ty v).meet (B.ty v) with
    | .ptr (.pv p) => if ((A.ty p).meet (B.ty p)).isPool then .ptr (.pv p) else .none
    | T => T,
   A.mv ++ B.mv⟩

def argOk (R : Rules) : Ty → Nat → Bool
  | .ptr (.pv q), p => !R.argTag || q == p
  | .ptr .stat, _ => !R.argTag
  | _, _ => false

/-- An argument for `_In_pool_of(b)` with `b` a block: tagged as the argument for `b` is. -/
def sameOk (R : Rules) : Ty → Ty → Bool
  | .ptr t, .ptr t' => !R.sameTag || t == t'
  | _, _ => false

/-- The argument for pointer parameter `k`: in the pool passed for the pool parameter it names, or
in the pool of the argument for the block it names. -/
def Ctx.ptrArgOk (A : Ctx) (R : Rules) (fn : Fn) (qs xs : List Nat) (k : Nat) : Bool :=
  let a := fn.aps.getD k 0
  if a < fn.npool then argOk R (A.ty (xs.getD k 0)) (qs.getD a 0)
  else sameOk R (A.ty (xs.getD k 0)) (A.ty (xs.getD (a - fn.npool) 0))

/-- No exclusivity: the same pointer may be passed for several parameters. -/
def Ctx.argsOk (A : Ctx) (R : Rules) (fn : Fn) (qs xs : List Nat) : Bool :=
  (List.range fn.npool).all (fun k => (A.ty (qs.getD k 0)).isPool) &&
  (List.range fn.aps.length).all (fun k => A.ptrArgOk R fn qs xs k)

def resTy (r : RTy) (qs : List Nat) : Ty :=
  match r with
  | .void => .none
  | .int => .int
  | .stat => .ptr .stat
  | .pool i => .ptr (.pv (qs.getD i 0))

def chk (R : Rules) (P : List Fn) : Ctx → Stmt → Option Ctx
  | A, .skip => some A
  | A, .seq a b => (chk R P A a).bind fun A1 => chk R P A1 b
  | A, .branch _ a b => (chk R P A a).bind fun A1 => (chk R P A b).map fun A2 => A1.join A2
  | A, .create p => if (A.ty p).isPool then none else some ((A.kill p).set p .own)
  | A, .destroy p => if A.mayEnd R p then some ((A.endP R p).set p .none) else none
  | A, .reset p => if A.mayEnd R p then some (A.endP R p) else none
  | A, .alloc x t _ => if (A.ty x).isPool || !A.tagOk t then none else some (A.set x (.ptr t))
  | A, .const x _ => if (A.ty x).isPool then none else some (A.set x .int)
  | A, .copy y x =>
    if (A.ty y).isPool then none else
    match A.ty x with
    | .int => some (A.set y .int)
    | .ptr t => some (A.set y (.ptr t))
    | .own => if R.unique then none else some (A.set y .own)
    | _ => none
  | A, .load y x _ =>
    if (A.ty y).isPool then none else
    match A.ty x with
    | .ptr t => some (A.set y (.ptr t))
    | _ => none
  | A, .store x f y =>
    match A.ty x with
    | .ptr t =>
      if R.countFixed && f == 0 then none else
      match A.ty y with
      | .int => some A
      | .ptr t' => if R.storeTag && t' != t then none else some A
      | _ => none
    | _ => none
  | A, .idx x _ =>
    match A.ty x with
    | .ptr _ => some A
    | _ => none
  | A, .shrink x _ =>
    match A.ty x with
    | .ptr _ => some A
    | _ => none
  | A, .gstore _ x =>
    match A.ty x with
    | .int => some A
    | .ptr .stat => some A
    | .ptr (.pv _) => if R.noGlobal then none else some A
    | _ => none
  | A, .gload y _ => if (A.ty y).isPool then none else some (A.set y (.ptr .stat))
  | A, .sload y x _ =>
    if (A.ty y).isPool then none else
    match A.ty x with
    | .ptr _ => some (A.set y (.ptr .stat))
    | _ => none
  | A, .sstore x _ y =>
    match A.ty x with
    | .ptr _ =>
      match A.ty y with
      | .int => some A
      | .ptr .stat => some A
      | .ptr (.pv _) => if R.staticField then none else some A
      | _ => none
    | _ => none
  | A, .call y f qs xs =>
    match P[f]? with
    | none => none
    | some fn => if (A.ty y).isPool || !A.argsOk R fn qs xs then none else some (A.set y (resTy fn.rty qs))
  | A, .newObj x f =>
    if R.scalarFields then none else
    match A.ty x with
    | .ptr _ => some { A with mv := A.mv.filter (· != (x, f)) }
    | _ => none
  | A, .freeObj x f =>
    if R.scalarFields || A.mv.contains (x, f) then none else
    match A.ty x with
    | .ptr _ => some { A with mv := (x, f) :: A.mv }
    | _ => none
  | A, .readObj x f =>
    if R.scalarFields || A.mv.contains (x, f) then none else
    match A.ty x with
    | .ptr _ => some A
    | _ => none
  | A, .view y x vt =>
    if (A.ty y).isPool || (R.viewNumbers && !vt.numbersOnly) then none else
    match A.ty x with
    | .ptr t => some (A.set y (if R.viewBorrows then .ptr t else .own))
    | _ => none
  | A, .vload y x vt f =>
    if (A.ty y).isPool || (R.viewNumbers && !vt.numbersOnly) then none else
    match A.ty x with
    -- A pointer slot is typed as a field of the source's pool would be.
    | .ptr t => some (A.set y (if vt.slots.getD f .num == .num then .int else .ptr t))
    | _ => none
  | A, .free x => if A.ty x == .own then some (A.set x .none) else none

/-- A function's context at entry: borrowed pool parameters, pointer parameters tagged with the
pool parameter their chain of `_In_pool_of` names ends at. -/
def Fn.ctx (fn : Fn) : Ctx :=
  ⟨fun v => if v < fn.npool then .bor
    else if v < fn.npool + fn.aps.length then .ptr (.pv (fn.root (v - fn.npool))) else .none, []⟩

def resOk : RTy → Ty → Bool
  | .void, _ => true
  | .int, .int => true
  | .stat, .ptr .stat => true
  | .pool i, .ptr (.pv p) => p == i
  | _, _ => false

def chkFn (R : Rules) (P : List Fn) (fn : Fn) : Bool :=
  (List.range fn.aps.length).all (fun k => decide (fn.root k < fn.npool)) &&
  (match fn.rty with
   | .pool i => decide (i < fn.npool)
   | _ => true) &&
  match chk R P fn.ctx fn.body with
  | some A => !R.resTag || resOk fn.rty (A.ty fn.res)
  | none => false

def Ctx.init : Ctx := ⟨fun _ => .none, []⟩

def checkProg (R : Rules) (P : List Fn) (main : Stmt) : Bool :=
  P.all (chkFn R P) && (chk R P Ctx.init main).isSome

def run (P : List Fn) (main : Stmt) : Out := exec P 1000 St.init main

end SafeC.Pool
