-- Safe C++ (`-fsafe-cxx`) borrow rules: paths and loans, the checker, and an abstract heap to judge it by.
namespace SafeCxx

/-! ## Paths and loans (rule 1) -/

/-- A path element: a field; `*` (Interior), exactly one step to an element of a library container or
view; `**` (AnyDepth), any number of steps, fields and the object itself included; or `idx k`, exactly
element `k` of a library container: the element pass `k` of a range-for over an owning container binds. -/
inductive El | fld (f : Nat) | star | any | idx (k : Nat) deriving DecidableEq, Repr

inductive Base | var (n : Nat) | param (n : Nat) | this | temp (n : Nat) deriving DecidableEq, Repr

/-- A loan is a path: a base and its elements. -/
structure Loan where
  base : Base
  els : List El
  deriving DecidableEq, Repr

/-- Rule 3 on the elements: stop at the first `*` or `**` on either side and say overlap. Two element
steps with pass indices compare their indices: elements of different passes are different elements. -/
def ov : List El → List El → Bool
  | [], _ => true
  | _ :: _, [] => true
  | .fld f :: p, .fld g :: q => f == g && ov p q
  | .fld _ :: _, .star :: _ => true
  | .fld _ :: _, .any :: _ => true
  | .fld _ :: _, .idx _ :: _ => true
  | .idx k :: p, .idx k' :: q => k == k' && ov p q
  | .idx _ :: _, .fld _ :: _ => true
  | .idx _ :: _, .star :: _ => true
  | .idx _ :: _, .any :: _ => true
  | .star :: _, _ :: _ => true
  | .any :: _, _ :: _ => true

/-- The variant that lets a `**` match one element and keeps comparing. Not used by the checker. -/
def ovElem : List El → List El → Bool
  | [], _ => true
  | _ :: _, [] => true
  | .fld f :: p, .fld g :: q => f == g && ovElem p q
  | .fld _ :: p, .star :: q => ovElem p q
  | .fld _ :: p, .any :: q => ovElem p q
  | .fld _ :: p, .idx _ :: q => ovElem p q
  | .idx _ :: p, _ :: q => ovElem p q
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
  | .idx _ :: _ => true

/-- Rule 4's second condition: walk the common prefix while the elements are equal and not `**` (a `*`
equal to a `*` continues the walk); `Q` has a `*` or `**` at or after the point where the walk stops. An
`idx k` is an element step like `*`: it continues the walk against a `*` or the same `idx k`. -/
def hit : List El → List El → Bool
  | [], _ => false
  | q@(_ :: _), [] => hasStar q
  | .fld f :: q, .fld g :: p => if f = g then hit q p else hasStar q
  | q@(.fld _ :: _), .star :: _ => hasStar q
  | q@(.fld _ :: _), .any :: _ => hasStar q
  | q@(.fld _ :: _), .idx _ :: _ => hasStar q
  | .star :: _, .fld _ :: _ => true
  | .star :: q, .star :: p => hit q p
  | .star :: q, .idx _ :: p => hit q p
  | .star :: _, .any :: _ => true
  | .idx _ :: _, .fld _ :: _ => true
  | .idx k :: q, .idx k' :: p => if k = k' then hit q p else true
  | .idx _ :: q, .star :: p => hit q p
  | .idx _ :: _, .any :: _ => true
  | .any :: _, _ :: _ => true

/-- The walk if a `**` equal to a `**` continued it too (rule 4 as first stated). Not used by the checker. -/
def hitStated : List El → List El → Bool
  | [], _ => false
  | q@(_ :: _), [] => hasStar q
  | .fld f :: q, .fld g :: p => if f = g then hitStated q p else hasStar q
  | q@(.fld _ :: _), .star :: _ => hasStar q
  | q@(.fld _ :: _), .any :: _ => hasStar q
  | q@(.fld _ :: _), .idx _ :: _ => hasStar q
  | .star :: _, .fld _ :: _ => true
  | .star :: q, .star :: p => hitStated q p
  | .star :: q, .idx _ :: p => hitStated q p
  | .star :: _, .any :: _ => true
  | .idx _ :: _, .fld _ :: _ => true
  | .idx k :: q, .idx k' :: p => if k = k' then hitStated q p else true
  | .idx _ :: q, .star :: p => hitStated q p
  | .idx _ :: _, .any :: _ => true
  | .any :: _, .idx _ :: _ => true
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

/-- Access through a view or iterator forgets pass indices: it may reach a sibling of any element step the
path leaves open, and a sibling of element `k` is not element `k`. -/
def eraseIdx : List El → List El
  | [] => []
  | .idx _ :: p => .star :: eraseIdx p
  | e :: p => e :: eraseIdx p

/-- `fld f`: `x.f`. `own`: library element access on an owner (`v[i]`, `front`, `begin`, `data`,
`optional::operator*`, a `string_view` or `span` made from an owner): adds `*`. `call`: any other call whose
result borrows from the argument (user functions and methods, `std::get`, view-class methods): adds `**`.
`thru`: library element access through a view or iterator (`sp[i]`, `*it`, `++it`): adds nothing (and
forgets pass indices). `pass k`: the element pass `k` of a range-for over an owner binds (`for (auto& x : c)`,
pass `k`): adds `idx k`. -/
inductive Op | fld (f : Nat) | own | call | thru | pass (k : Nat) deriving DecidableEq, Repr

def Op.apply (cap : Nat) : Op → Loan → Loan
  | .fld f, L => ext cap L (.fld f)
  | .own, L => ext cap L .star
  | .call, L => ext cap L .any
  | .thru, L => { L with els := eraseIdx L.els }
  | .pass k, L => ext cap L (.idx k)

def applyOps (cap : Nat) : List Op → Loan → Loan
  | [], L => L
  | o :: os, L => applyOps cap os (o.apply cap L)

/-- Where a borrow starts: `&x` or a reference to `x`, or the loans another borrow (a view) holds. -/
inductive Src | place (b : Base) | held (r : Nat) deriving DecidableEq, Repr

structure Ex where
  src : Src
  ops : List Op
  deriving DecidableEq, Repr

/-- One element of a value holding several borrows (a container of views): whether a write can go through
it (a non-const view), and whether what its loans point to may own memory, so that a write there may move
or free something below it (an element that is not trivially destructible). -/
structure ElemKind where
  mutable : Bool
  owns : Bool
  deriving DecidableEq, Repr

/-- A write through the element may move memory. -/
def ElemKind.moves (k : ElemKind) : Bool := k.mutable && k.owns

/-- `bor r e`: borrow `r` now holds the loans of `e`. `modify e`: a modifying operation on the object
`e` names (a non-const call, a non-const reference argument, a write through a view). `endScope b`: the
scope of `b` ends; an exception into a handler is the `endScope` of each variable it leaves. `enterScope b`:
the scope of `b` begins again: a variable declared in a loop body gets a new lifetime each pass (loans on
its old lifetime stay ended). `multi r es`:
`r` is a value holding several borrows, one element per `(r', k)` in `es`, a copy of borrow `r'` of kind
`k` (`std::vector<std::span<Node>> views{a, b}`). It holds the loans of all its elements, and access
through it (`views[i][j]`, as `⟨.held r, os⟩`) gives a borrow with all of them, as the compiler does.
`outFlow outs ins`: the out-parameter part of a call. Each borrow in `outs` is what an argument the callee
may change holds (a non-const reference or pointer, a span of views, the object of a non-const method);
after the call it holds its own loans and those of every borrow in `ins` (the call's other arguments), as
the callee may store any of them there. In the run below it may point to any of those places.
`suspend`: a `co_await`. Other code runs (the awaited task, or whatever resumes the frame) with no access
to anything the frame borrows: exclusivity means nothing outside the frame holds mutable access to it. The
checker does nothing at it: it neither ends a loan nor keeps one alive. -/
inductive Ins
  | bor (r : Nat) (e : Ex)
  | modify (e : Ex)
  | endScope (b : Base)
  | enterScope (b : Base)
  | use (r : Nat)
  | multi (r : Nat) (es : List (Nat × ElemKind))
  | outFlow (outs ins : List Nat)
  | suspend
  deriving Repr

def Ins.ex? : Ins → Option Ex
  | .bor _ e | .modify e => some e
  | _ => none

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

/-- The overlap rule, checked as a value holding several borrows is built. Each element is an argument of
rule 5, with its loans, that can write if a write through it may move memory. So an element that can move
memory may not overlap (rule 3) any other element, whatever that one's kind, and two elements neither of
which can move memory are not compared. One borrow put in twice (`vector<span<Node>>(2, s)`) overlaps
itself. A function given the value treats its elements as distinct elements of one container; this is
what makes that right where it matters: no write through one element moves the place of another. -/
def multiOk (es : List (ElemKind × List Loan)) : Bool := callOk (es.map fun e => ⟨e.1.moves, e.2⟩)

/-- One step, with the invalidation predicate `fl` and the overlap rule `mo` as parameters so `Holes` can
run other readings of rule 4, and the checker without the overlap rule. -/
def stepA (cap : Nat) (fl : Loan → Loan → Bool) (mo : List (ElemKind × List Loan) → Bool) (st : St) :
    Ins → Option St
  | .bor r e => (evalA cap st e).map fun ls =>
      { st with bor := upd st.bor r (ls.map fun L => (L, !st.dead L.base)) }
  | .modify e => (evalA cap st e).map fun ls => kill st fun Q => ls.any fun P => fl Q P
  | .endScope b => some { kill st (·.base == b) with dead := updB st.dead b true }
  | .enterScope b => some { st with dead := updB st.dead b false }
  | .use r => if (st.bor r).all (·.2) then some st else none
  | .multi r es =>
    if es.all (fun e => (st.bor e.1).all (·.2)) && mo (es.map fun e => (e.2, (st.bor e.1).map (·.1))) then
      some { st with bor := upd st.bor r (es.flatMap fun e => st.bor e.1) } else none
  | .outFlow outs ins =>
    some { st with bor := fun r => if outs.contains r then st.bor r ++ ins.flatMap st.bor else st.bor r }
  | .suspend => some st

def runA (cap : Nat) (fl : Loan → Loan → Bool) (mo : List (ElemKind × List Loan) → Bool) :
    St → List Ins → Bool
  | _, [] => true
  | st, i :: is => match stepA cap fl mo st i with
    | some st' => runA cap fl mo st' is
    | none => false

/-- The checker without the overlap rule: rules 2 to 6 on the straight-line run. -/
def checkFlow (cap : Nat) (is : List Ins) : Bool := runA cap (flag cap) (fun _ => true) St.init is
def check (cap : Nat) (is : List Ins) : Bool := runA cap (flag cap) multiOk St.init is
def checkStated (cap : Nat) (is : List Ins) : Bool := runA cap (flagStated cap) multiOk St.init is

/-! ### Range-for

`for (auto& x : c) body` over a container `c` that owns its elements, run for `n` passes, is the straight-line
program below: the checker sees the loop unrolled. `it` is the loop's iterator (`begin()`, `c.*`). Each pass
uses it (`it != end`, `*it`), binds `x` to element `k` of `c` (`pass k`, so `c.[k]`) and runs the body of pass
`k`; the last test uses `it` once more. Anything that may move `c`'s elements (a change to `c`, or to
something that owns `c`) invalidates `it` (rule 4), so the next use of `it` rejects the loop: modifying `c`
in the body is rejected without a rule of its own. Loans taken through `x` carry the pass index, so loans of
different passes do not overlap (rule 3); of the same pass, they do. The compiler, which checks the body once,
gives up the index (falls back to `*`) where one pass index cannot tell two loans apart: nested loops over `c`,
two loops over `c` into one container, a borrow of `c` itself. -/
def rangeFor (it x : Nat) (c : Base) (os : List Op) (n : Nat) (body : Nat → List Ins) : List Ins :=
  .bor it ⟨.place c, os ++ [.own]⟩ ::
    ((List.range n).flatMap (fun k => .use it :: .bor x ⟨.place c, os ++ [.pass k]⟩ :: body k) ++ [.use it])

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
  | idx {p c} (k : Nat) : Conc p c → Conc (.idx k :: p) (.elem k :: c)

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

/-- A write moves nothing. -/
def NoMove (h h' : Heap) : Prop := ∀ b q, h'.addr b q = h.addr b q

/-! ## Concrete runs -/

/-- `own`: one element step. `call`: anything inside (`d`). `thru`: a sibling element. `pass k`: element `k`. -/
inductive OpsC : List Op → List CEl → List CEl → Prop
  | nil {c} : OpsC [] c c
  | fld {os c c' f} : OpsC os (c ++ [.fld f]) c' → OpsC (.fld f :: os) c c'
  | own {os c c'} (k : Nat) : OpsC os (c ++ [.elem k]) c' → OpsC (.own :: os) c c'
  | call {os c c'} (d : List CEl) : OpsC os (c ++ d) c' → OpsC (.call :: os) c c'
  | thru {os c0 c' k} (k' : Nat) : OpsC os (c0 ++ [.elem k']) c' → OpsC (.thru :: os) (c0 ++ [.elem k]) c'
  | pass {os c c'} (k : Nat) : OpsC os (c ++ [.elem k]) c' → OpsC (.pass k :: os) c c'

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

/-- One step, with the heap changes a `modify` may make as a parameter `W` (`Write` for one function's own
places; `RealW` below for a function given a value holding several borrows). A `modify` writes at one of
the places `e` evaluates to: through a value holding several borrows, at the place of one element. -/
inductive StepW (W : Base → List CEl → Heap → Heap → Prop) : CSt → Ins → CSt → Prop
  | bor {s r e cs} : EvC s e cs →
      StepW W s (.bor r e) { s with bor := upd s.bor r (cs.map fun c => (c.1, c.2, s.h.addr c.1 c.2)) }
  | modify {s e cs b p h'} : EvC s e cs → (b, p) ∈ cs → W b p s.h h' → StepW W s (.modify e) { s with h := h' }
  | endScope {s b} : StepW W s (.endScope b) { s with alive := updB s.alive b false }
  | enterScope {s b} : StepW W s (.enterScope b) { s with alive := updB s.alive b true }
  | use {s r} : StepW W s (.use r) s
  | multi {s r es} : StepW W s (.multi r es) { s with bor := upd s.bor r (es.flatMap fun e => s.bor e.1) }
  | outFlow {s outs ins} : StepW W s (.outFlow outs ins)
      { s with bor := fun r => if outs.contains r then s.bor r ++ ins.flatMap s.bor else s.bor r }
  | suspend {s h'} : NoMove s.h h' → StepW W s .suspend { s with h := h' }

/-- Some run reaches a use of a dangling borrow: `use r`, or going through `r` in an expression. -/
inductive BadW (W : Base → List CEl → Heap → Heap → Prop) : CSt → List Ins → Prop
  | use {s r x is} : x ∈ s.bor r → Dangles s x → BadW W s (.use r :: is)
  | deref {s i r os x is} : i.ex? = some ⟨.held r, os⟩ → x ∈ s.bor r → Dangles s x → BadW W s (i :: is)
  | step {s s' i is} : StepW W s i s' → BadW W s' is → BadW W s (i :: is)

abbrev StepC := StepW Write
abbrev Bad := BadW Write

/-! ## A function given a value holding several borrows

`void visit(std::vector<std::span<Node>> views)` is checked on its own. Its parameter is a base `pb`, and
`views[i][j]` is `pb.*`: rule 4 treats the places reached through it as elements of one container,
distinct places none of which is inside another. At run time element `k` of `pb` is the place the value's
`k`-th borrow points to (one place per element: the fragment modeled). `σ b c` is the place at run time of
the place `(b, c)` the function names.

The function's run is judged on the real heap, seen through `σ`: `Heap.view` keeps the addresses only
(a dangling borrow is decided by addresses; values written through one element may show through another,
which the overlap rule allows for elements that own nothing). -/

def Heap.view (σ : Base → List CEl → Base × List CEl) (h : Heap) : Heap :=
  ⟨fun b c => h.addr (σ b c).1 (σ b c).2, fun _ _ => 0⟩

/-- A `modify` the function makes at its place `(b, p)`, at run time: a write at `σ b p`. Through element
`k` of the value (`pb.elem k ...`) it happens only if that element can write (the compiler's const check),
and moves nothing if what the element points to owns nothing (writing a trivially destructible object
frees nothing). -/
def RealWrite (σ : Base → List CEl → Base × List CEl) (pb : Base) (ks : List ElemKind) (b : Base)
    (p : List CEl) (h h' : Heap) : Prop :=
  Write (σ b p).1 (σ b p).2 h h' ∧
  ∀ k r e, b = pb → p = .elem k :: r → ks[k]? = some e → e.mutable = true ∧ (e.owns = false → NoMove h h')

/-- The run as seen through `σ`: the heaps are views of real heaps, a `modify` is a real write `R`. -/
def RealW (σ : Base → List CEl → Base × List CEl) (R : Base → List CEl → Heap → Heap → Prop)
    (b : Base) (p : List CEl) (H H' : Heap) : Prop :=
  ∃ h h', H = h.view σ ∧ H' = h'.view σ ∧ R b p h h'

/-- Every real write, seen through `σ`, is a `Write` at the place the function named: the function's
picture of its places is right. -/
def Faithful (σ : Base → List CEl → Base × List CEl) (R : Base → List CEl → Heap → Heap → Prop) : Prop :=
  ∀ b p h h', R b p h h' → Write b p (h.view σ) (h'.view σ)

/-- `(b, p)` is reached through one of the `n` elements of the value at `pb`. -/
def ThruElem (pb : Base) (n : Nat) (b : Base) (p : List CEl) : Prop :=
  b = pb ∧ ∃ k r, k < n ∧ p = .elem k :: r

/-- Element `k` is one place at run time, and the function's steps below it are steps below that place. -/
def ElemsAt (σ : Base → List CEl → Base × List CEl) (pb : Base) (n : Nat) : Prop :=
  ∀ k, k < n → ∃ B T, ∀ r, σ pb (.elem k :: r) = (B, T ++ r)

/-- A real write at `σ b p` moves the place of `(b', q)` only where a write at `(b, p)` may move `(b', q)`. -/
def Reflects (σ : Base → List CEl → Base × List CEl) (b : Base) (p : List CEl) (b' : Base) (q : List CEl) : Prop :=
  (σ b' q).1 = (σ b p).1 → UnderBuf (σ b p).2 (σ b' q).2 → b' = b ∧ UnderBuf p q

/-- The standing assumption, for every pair of places not both reached through the value's elements: the
function's own places, and the places reached through its parameters, are as apart at run time as the
function takes them to be (what "different bases never share storage" says inside one function). -/
def Standing (σ : Base → List CEl → Base × List CEl) (pb : Base) (n : Nat) : Prop :=
  ∀ b p b' q, ¬ (ThruElem pb n b p ∧ ThruElem pb n b' q) → Reflects σ b p b' q

/-- A concrete `σ` for a value whose elements point to the places `ts`. The real heap keeps the
function's own storage (under a `fld 0` step) apart from the storage reached through the value (under
`fld 1`), so `Standing` holds and only the elements can overlap each other. -/
def atElems (pb : Base) (ts : List (Base × List CEl)) (b : Base) : List CEl → Base × List CEl
  | .elem k :: r =>
    if b = pb then
      match ts[k]? with
      | some t => (t.1, .fld 1 :: (t.2 ++ r))
      | none => (b, .fld 0 :: .elem k :: r)
    else (b, .fld 0 :: .elem k :: r)
  | c => (b, .fld 0 :: c)

end SafeCxx
