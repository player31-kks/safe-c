-- Safe C++ (`-fsafe-cxx`) borrow rules: paths and loans, the checker, and an abstract heap to judge it by.
namespace SafeCxx

/-! ## Paths and loans (rule 1) -/

/-- A path element: a field; `*` (Interior), exactly one step to an element of a library container or
view; or `**` (AnyDepth), any number of steps, fields and the object itself included. -/
inductive El | fld (f : Nat) | star | any deriving DecidableEq, Repr

inductive Base | var (n : Nat) | param (n : Nat) | this | temp (n : Nat) deriving DecidableEq, Repr

/-- A loan is a path: a base and its elements. -/
structure Loan where
  base : Base
  els : List El
  deriving DecidableEq, Repr

/-- Rule 3 on the elements: stop at the first `*` or `**` on either side and say overlap. -/
def ov : List El → List El → Bool
  | [], _ => true
  | _ :: _, [] => true
  | .fld f :: p, .fld g :: q => f == g && ov p q
  | .fld _ :: _, .star :: _ => true
  | .fld _ :: _, .any :: _ => true
  | .star :: _, _ :: _ => true
  | .any :: _, _ :: _ => true

/-- The variant that lets a `**` match one element and keeps comparing. Not used by the checker. -/
def ovElem : List El → List El → Bool
  | [], _ => true
  | _ :: _, [] => true
  | .fld f :: p, .fld g :: q => f == g && ovElem p q
  | .fld _ :: p, .star :: q => ovElem p q
  | .fld _ :: p, .any :: q => ovElem p q
  | .star :: p, _ :: q => ovElem p q
  | .any :: p, _ :: q => ovElem p q

/-- Rule 3: same base, and the elements may overlap. -/
def mayOv (a b : Loan) : Bool := a.base == b.base && ov a.els b.els

/-- Has a `*` or a `**`. -/
def hasStar : List El → Bool
  | [] => false
  | .fld _ :: p => hasStar p
  | .star :: _ => true
  | .any :: _ => true

/-- Rule 4's second condition: walk the common prefix while the elements are equal and not `**` (a `*`
equal to a `*` continues the walk); `Q` has a `*` or `**` at or after the point where the walk stops. -/
def hit : List El → List El → Bool
  | [], _ => false
  | q@(_ :: _), [] => hasStar q
  | .fld f :: q, .fld g :: p => if f = g then hit q p else hasStar q
  | q@(.fld _ :: _), .star :: _ => hasStar q
  | q@(.fld _ :: _), .any :: _ => hasStar q
  | .star :: _, .fld _ :: _ => true
  | .star :: q, .star :: p => hit q p
  | .star :: _, .any :: _ => true
  | .any :: _, _ :: _ => true

/-- The walk if a `**` equal to a `**` continued it too (rule 4 as first stated). Not used by the checker. -/
def hitStated : List El → List El → Bool
  | [], _ => false
  | q@(_ :: _), [] => hasStar q
  | .fld f :: q, .fld g :: p => if f = g then hitStated q p else hasStar q
  | q@(.fld _ :: _), .star :: _ => hasStar q
  | q@(.fld _ :: _), .any :: _ => hasStar q
  | .star :: _, .fld _ :: _ => true
  | .star :: q, .star :: p => hitStated q p
  | .star :: _, .any :: _ => true
  | .any :: _, .fld _ :: _ => true
  | .any :: _, .star :: _ => true
  | .any :: q, .any :: p => hitStated q p

/-- Rule 4: a modifying operation at `P` invalidates the held loan `Q`. -/
def flag (cap : Nat) (Q P : Loan) : Bool := mayOv Q P && (hit Q.els P.els || decide (cap ≤ Q.els.length))

def flagStated (cap : Nat) (Q P : Loan) : Bool :=
  mayOv Q P && (hitStated Q.els P.els || decide (cap ≤ Q.els.length))

/-! ## Creating borrows (rule 2) -/

/-- Extend a loan by one element; a loan at the depth cap stays as it is and stands for anything deeper. -/
def ext (cap : Nat) (L : Loan) (e : El) : Loan :=
  if L.els.length < cap then { L with els := L.els ++ [e] } else L

/-- `fld f`: `x.f`. `own`: library element access on an owner (`v[i]`, `front`, `begin`, `data`,
`optional::operator*`, a `string_view` or `span` made from an owner): adds `*`. `call`: any other call whose
result borrows from the argument (user functions and methods, `std::get`, view-class methods): adds `**`.
`thru`: library element access through a view or iterator (`sp[i]`, `*it`, `++it`): adds nothing. -/
inductive Op | fld (f : Nat) | own | call | thru deriving DecidableEq, Repr

def Op.apply (cap : Nat) : Op → Loan → Loan
  | .fld f, L => ext cap L (.fld f)
  | .own, L => ext cap L .star
  | .call, L => ext cap L .any
  | .thru, L => L

def applyOps (cap : Nat) : List Op → Loan → Loan
  | [], L => L
  | o :: os, L => applyOps cap os (o.apply cap L)

/-- Where a borrow starts: `&x` or a reference to `x`, or the loans another borrow (a view) holds. -/
inductive Src | place (b : Base) | held (r : Nat) deriving DecidableEq, Repr

structure Ex where
  src : Src
  ops : List Op
  deriving DecidableEq, Repr

/-- `bor r e`: borrow `r` now holds the loans of `e`. `modify e`: a modifying operation on the object
`e` names (a non-const call, a non-const reference argument, a write through a view). `endScope b`: the
scope of `b` ends; an exception into a handler is the `endScope` of each variable it leaves. -/
inductive Ins
  | bor (r : Nat) (e : Ex)
  | modify (e : Ex)
  | endScope (b : Base)
  | use (r : Nat)
  deriving Repr

def Ins.ex? : Ins → Option Ex
  | .bor _ e | .modify e => some e
  | _ => none

/-! ## The checker -/

def upd {α} (g : Nat → α) (x : Nat) (v : α) : Nat → α := fun y => if y = x then v else g y
def updB {α} (g : Base → α) (x : Base) (v : α) : Base → α := fun y => if y = x then v else g y

/-- Each borrow's loans, each with whether it is still valid; the variables whose scope ended. -/
structure St where
  bor : Nat → List (Loan × Bool)
  dead : Base → Bool

def St.init : St := ⟨fun _ => [], fun _ => false⟩

/-- Using a borrow with an invalid loan is an error (`none`). -/
def evalA (cap : Nat) (st : St) : Ex → Option (List Loan)
  | ⟨.place b, os⟩ => some [applyOps cap os ⟨b, []⟩]
  | ⟨.held r, os⟩ =>
    if (st.bor r).all (·.2) then some ((st.bor r).map fun x => applyOps cap os x.1) else none

def kill (st : St) (p : Loan → Bool) : St :=
  { st with bor := fun r => (st.bor r).map fun x => (x.1, x.2 && !p x.1) }

/-- One step, with the invalidation predicate `fl` as a parameter so `Holes` can run other readings of rule 4. -/
def stepA (cap : Nat) (fl : Loan → Loan → Bool) (st : St) : Ins → Option St
  | .bor r e => (evalA cap st e).map fun ls =>
      { st with bor := upd st.bor r (ls.map fun L => (L, !st.dead L.base)) }
  | .modify e => (evalA cap st e).map fun ls => kill st fun Q => ls.any fun P => fl Q P
  | .endScope b => some { kill st (·.base == b) with dead := updB st.dead b true }
  | .use r => if (st.bor r).all (·.2) then some st else none

def runA (cap : Nat) (fl : Loan → Loan → Bool) : St → List Ins → Bool
  | _, [] => true
  | st, i :: is => match stepA cap fl st i with
    | some st' => runA cap fl st' is
    | none => false

def check (cap : Nat) (is : List Ins) : Bool := runA cap (flag cap) St.init is
def checkStated (cap : Nat) (is : List Ins) : Bool := runA cap (flagStated cap) St.init is

/-! ## Call exclusivity (rule 5) -/

/-- An argument: whether it can mutate (non-const reference, writable view, object of a non-const
method), and its loans. -/
structure Arg where
  mutable : Bool
  loans : List Loan

def noOv (a b : Arg) : Bool := a.loans.all fun l => b.loans.all fun m => !mayOv l m
def compat (a b : Arg) : Bool := (!a.mutable || noOv a b) && (!b.mutable || noOv b a)

def callOk : List Arg → Bool
  | [] => true
  | a :: as => as.all (compat a) && callOk as

/-! ### Iterator ranges

A user function's iterator parameters are grouped by container type into ranges (`first`, `last`):
the compiler exempts two arguments of one range from rule 5, since `f(v.begin(), v.end())` overlaps on
purpose. In exchange the callee's body gives each iterator parameter the loans of every other parameter of
its range, so a change through one ends borrows taken through the others. Arguments of different ranges
are compared as usual. -/

/-- An argument and its range, if it is one of a user function's iterator parameters. -/
abbrev RArg := Arg × Option Nat

def sameRange (a b : RArg) : Bool := a.2.isSome && a.2 == b.2
def compatR (a b : RArg) : Bool := sameRange a b || compat a.1 b.1

def callOkR : List RArg → Bool
  | [] => true
  | a :: as => as.all (compatR a) && callOkR as

/-- The loans the callee's body gives parameter `a`: its own, or for an iterator, those of its whole range. -/
def calleeLoans (as : List RArg) (a : RArg) : List Loan :=
  if a.2.isSome then (as.filter (sameRange a)).flatMap (·.1.loans) else a.1.loans

/-! ## The abstract heap

The library assumption, made explicit here: each element of a library container or view sits in the
container's storage (a concrete `elem k` step below the container), elements are distinct places
(`elem k` for different `k`), and only an operation on the container itself or on something that owns it
can move or free them. An operation on an element moves only what is below that element. Library view and
iterator access yields another element of the same container (`OpsC.thru`). -/

/-- A concrete step: a field (the sub-object is inline) or to element `k` of a container. -/
inductive CEl | fld (f : Nat) | elem (k : Nat) deriving DecidableEq, Repr

/-- The concrete paths an abstract path stands for. -/
inductive Conc : List El → List CEl → Prop
  | nil : Conc [] []
  | fld {p c f} : Conc p c → Conc (.fld f :: p) (.fld f :: c)
  | star {p c} (k : Nat) : Conc p c → Conc (.star :: p) (.elem k :: c)
  | any {p c} (d : List CEl) : Conc p c → Conc (.any :: p) (d ++ c)

/-- With the depth cap: a path at the cap stands for any deeper path. -/
def ConcC (cap : Nat) (L : List El) (c : List CEl) : Prop :=
  (L.length < cap ∧ Conc L c) ∨ (cap ≤ L.length ∧ Conc (L ++ [.any]) c)

/-- `q` is inside `p` past at least one element step: an operation at `p` may move it. -/
def UnderBuf (p q : List CEl) : Prop := ∃ m k n, q = p ++ (m ++ CEl.elem k :: n)

/-- Each location's address and contents. -/
structure Heap where
  addr : Base → List CEl → Nat
  val : Base → List CEl → Nat

/-- A modifying operation on the object at `(b, p)`: it may change anything inside `p`, but only moves
(frees) what is under an element step below `p`; sub-objects at fields stay put. -/
structure Write (b : Base) (p : List CEl) (h h' : Heap) : Prop where
  frame : ∀ b' q, ¬ (b' = b ∧ p <+: q) → h'.addr b' q = h.addr b' q ∧ h'.val b' q = h.val b' q
  inline : ∀ q, ¬ UnderBuf p q → h'.addr b q = h.addr b q

/-! ## Concrete runs -/

/-- `own`: one element step. `call`: anything inside (`d`). `thru`: a sibling element. -/
inductive OpsC : List Op → List CEl → List CEl → Prop
  | nil {c} : OpsC [] c c
  | fld {os c c' f} : OpsC os (c ++ [.fld f]) c' → OpsC (.fld f :: os) c c'
  | own {os c c'} (k : Nat) : OpsC os (c ++ [.elem k]) c' → OpsC (.own :: os) c c'
  | call {os c c'} (d : List CEl) : OpsC os (c ++ d) c' → OpsC (.call :: os) c c'
  | thru {os c0 c' k} (k' : Nat) : OpsC os (c0 ++ [.elem k']) c' → OpsC (.thru :: os) (c0 ++ [.elem k]) c'

inductive All2 {α β} (R : α → β → Prop) : List α → List β → Prop
  | nil : All2 R [] []
  | cons {a b as bs} : R a b → All2 R as bs → All2 R (a :: as) (b :: bs)

/-- A borrow holds, for each loan, a place it may point to and that place's address when borrowed. -/
structure CSt where
  h : Heap
  alive : Base → Bool
  bor : Nat → List (Base × List CEl × Nat)

def CSt.init (h : Heap) : CSt := ⟨h, fun _ => true, fun _ => []⟩

/-- The place's variable is out of scope, or the memory there was freed (it moved). -/
def Dangles (s : CSt) (x : Base × List CEl × Nat) : Prop :=
  s.alive x.1 = false ∨ s.h.addr x.1 x.2.1 ≠ x.2.2

inductive EvC (s : CSt) : Ex → List (Base × List CEl) → Prop
  | place {b os c} : OpsC os [] c → EvC s ⟨.place b, os⟩ [(b, c)]
  | held {r os cs} : All2 (fun x y => x.1 = y.1 ∧ OpsC os x.2.1 y.2) (s.bor r) cs → EvC s ⟨.held r, os⟩ cs

inductive StepC : CSt → Ins → CSt → Prop
  | bor {s r e cs} : EvC s e cs →
      StepC s (.bor r e) { s with bor := upd s.bor r (cs.map fun c => (c.1, c.2, s.h.addr c.1 c.2)) }
  | modify {s e cs b p h'} : EvC s e cs → (b, p) ∈ cs → Write b p s.h h' → StepC s (.modify e) { s with h := h' }
  | endScope {s b} : StepC s (.endScope b) { s with alive := updB s.alive b false }
  | use {s r} : StepC s (.use r) s

/-- Some run reaches a use of a dangling borrow: `use r`, or going through `r` in an expression. -/
inductive Bad : CSt → List Ins → Prop
  | use {s r x is} : x ∈ s.bor r → Dangles s x → Bad s (.use r :: is)
  | deref {s i r os x is} : i.ex? = some ⟨.held r, os⟩ → x ∈ s.bor r → Dangles s x → Bad s (i :: is)
  | step {s s' i is} : StepC s i s' → Bad s' is → Bad s (i :: is)

end SafeCxx
