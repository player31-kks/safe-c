-- Safe C++ borrow rules compose across calls: if every function passes the checker, no run of the whole
-- program, at any call depth, uses a dangling borrow.
import SafeCxx.Join
namespace SafeCxx

/-! ## Programs -/

/-- A parameter: a reference to one place, with the kind of what it points to (`T&` or `const T&`, and
whether `T` may own memory); or a value holding several borrows, with the kind of each element. -/
inductive Par | ref (k : ElemKind) | many (ks : List ElemKind)
  deriving DecidableEq, Repr

/-- An argument: the borrow expression for a reference parameter, or one per element of a value holding
several borrows (`visit({std::span(a), std::span(b)})`). -/
inductive CArg | ref (e : Ex) | many (es : List Ex)
  deriving DecidableEq, Repr

def CArg.exs : CArg → List Ex
  | .ref e => [e]
  | .many es => es

/-- An instruction of a function body: one of the straight-line instructions, a call, `if (c) t else e`
(`br t e`: either branch runs; the condition is part of the code before it), or a loop (`loop b`: the body
runs any number of times, zero included: `while`, `for`, `do`, a range-for, `goto` back). -/
inductive PIns
  | ins (i : Ins) | call (f : Nat) (args : List CArg) | br (t e : List PIns) | loop (b : List PIns)
  /-- A call through a function pointer, a virtual function or a `std::function`: the callee is any function of
  the program whose parameters are `ps`. -/
  | icall (ps : List Par) (args : List CArg)
  /-- `T& r = f(args)`: a call whose result is a borrow. The callee's result is what its borrow `retB` holds when its
  body ends; the caller's `r` then holds it. -/
  | callR (r f : Nat) (args : List CArg)
  deriving Repr

structure Fn where
  params : List Par
  body : List PIns

/-- A program: every function, by name. -/
abbrev Prog := Nat → Fn

/-! ## The checker at a call

The caller checks a call `f(args)` with what it knows of `f`: the kinds of its parameters. Each argument's
borrows must be valid; rule 5 compares the arguments' loans; a value holding several borrows must pass the
overlap rule; and the call is a modifying operation through every argument that can write, so rule 4 ends
the borrows those writes may free. -/

def Par.mutable : Par → Bool
  | .ref k => k.mutable
  | .many ks => ks.any (·.mutable)

/-- Each element of a value holding several borrows, with its kind and its loans, if every element's
borrows are valid and there is one element per kind. -/
def evalElems (cap : Nat) (st : St) : List Ex → List ElemKind → Option (List (ElemKind × List Loan))
  | [], [] => some []
  | e :: es, k :: ks => match evalA cap st e, evalElems cap st es ks with
    | some l, some ls => some ((k, l) :: ls)
    | _, _ => none
  | _, _ => none

/-- An argument's loans, if its borrows are valid and its shape matches the parameter. A value holding
several borrows is built here, element by element, and must pass the overlap rule on its elements' loans. -/
def evalArg (cap : Nat) (st : St) : CArg → Par → Option Arg
  | .ref e, .ref k => (evalA cap st e).map fun ls => ⟨k.mutable, ls⟩
  | .many es, .many ks => match evalElems cap st es ks with
    | some ls => if multiOk ls then some ⟨ls.any (·.1.mutable), ls.flatMap (·.2)⟩ else none
    | none => none
  | _, _ => none

def evalArgs (cap : Nat) (st : St) : List CArg → List Par → Option (List Arg)
  | [], [] => some []
  | a :: as, p :: ps => match evalArg cap st a p, evalArgs cap st as ps with
    | some x, some xs => some (x :: xs)
    | _, _ => none
  | _, _ => none

def callKill (cap : Nat) (as : List Arg) (Q : Loan) : Bool :=
  as.any fun a => a.mutable && a.loans.any fun P => flag cap Q P

def stepP (cap : Nat) (P : Prog) (st : St) : PIns → Option St
  | .ins i => stepA cap (flag cap) multiOk st i
  | .call f args => match evalArgs cap st args (P f).params with
    | some as => if callOk as then some (kill st (callKill cap as)) else none
    | none => none
  | .br _ _ | .loop _ | .icall _ _ | .callR _ _ _ => none

/-- Every parameter is a reference to something that owns nothing (a number, an enum, a trivially destructible
object): what the compiler requires of a call through a function pointer (SCX0152 refuses any other). -/
def noOwn (ps : List Par) : Bool := ps.all fun | .ref k => !k.owns | .many _ => false

/-- The checker at an indirect call: the step of a direct call, from the signature `ps` alone. Rule 5 is not
needed where no parameter owns anything, since a write through such a parameter moves nothing. -/
def stepI (cap : Nat) (ps : List Par) (st : St) (args : List CArg) : Option St :=
  match evalArgs cap st args ps with
  | some as => if callOk as || noOwn ps then some (kill st (callKill cap as)) else none
  | none => none

/-- The borrow names and variables an instruction writes: `rs` and `bs` of `Dom`. -/
def Ins.names : Ins → List Nat × List Base
  | .bor r _ | .multi r _ => ([r], [])
  | .outFlow outs _ => (outs, [])
  | .endScope b | .enterScope b => ([], [b])
  | _ => ([], [])

mutual
def PIns.names : PIns → List Nat × List Base
  | .ins i => i.names
  | .call _ _ | .icall _ _ => ([], [])
  | .callR r _ _ => ([r], [])
  | .br t e => ((namesL t).1 ++ (namesL e).1, (namesL t).2 ++ (namesL e).2)
  | .loop b => namesL b
def namesL : List PIns → List Nat × List Base
  | [] => ([], [])
  | i :: is => (i.names.1 ++ (namesL is).1, i.names.2 ++ (namesL is).2)
end


/-! ### Returned borrows

A function's result is the borrow `retB` when its body ends. The callee's side (`retOk`): every loan of it is
valid and on a reference parameter, never on the callee's own variables or temporaries: the compiler's rule that
a returned borrow comes from a `[[clang::lifetimebound]]` parameter (here every reference parameter is one). The
caller's side (`retStep`): the result holds the loans of the arguments, each extended by `**` (rule 2's call). -/

def retB : Nat := 1000

def Par.isRef : Par → Bool
  | .ref _ => true
  | .many _ => false

def retOk (ps : List Par) (a : St) : Bool :=
  (a.bor retB).all fun x => x.2 && match x.1.base with
    | .param i => ((ps[i]?).map Par.isRef).getD false
    | _ => false

def retStep (cap r : Nat) (a : St) (as : List Arg) : St :=
  { a with bor := upd a.bor r ((as.flatMap (·.loans)).map fun L => (Op.call.apply cap L, !a.dead L.base)) }
/-- Rounds a loop's fixpoint search may take before the loop is rejected. -/
def loopFuel : Nat := 8

/-! ### Control flow

The checker is a dataflow analysis, as the compiler's is. At the end of an `if`, the state is the join of the
two branches' (`join`: a borrow may hold what either branch gave it, a loan ended on either path is ended). At
a loop, the state at the head is a fixpoint: the entry state joined with what each pass of the body gives,
until a pass adds nothing (`iterFix`). The body and the code after the loop are checked from that state.
An instruction that writes a name outside the function's domain is rejected (`insOk`); the domain is what
the body writes (`namesL`), so this never rejects a body checked on its own. -/

mutual
def chk (cap : Nat) (P : Prog) (rs : List Nat) (bs : List Base) : St → List PIns → Option St
  | a, [] => some a
  | a, i :: is => match chk1 cap P rs bs a i with
    | some a' => chk cap P rs bs a' is
    | none => none
def chk1 (cap : Nat) (P : Prog) (rs : List Nat) (bs : List Base) : St → PIns → Option St
  | a, .ins i => if insOk rs bs i then stepP cap P a (.ins i) else none
  | a, .call f args => stepP cap P a (.call f args)
  | a, .icall ps args => stepI cap ps a args
  | a, .callR r f args => if rs.contains r then
      match stepP cap P a (.call f args), evalArgs cap a args (P f).params with
      | some a1, some as => some (retStep cap r a1 as)
      | _, _ => none
    else none
  | a, .br t e => match chk cap P rs bs a t, chk cap P rs bs a e with
    | some x, some y => some (join x y)
    | _, _ => none
  | a, .loop b => iterFix rs bs (fun x => chk cap P rs bs x b) loopFuel a
end

def runP (cap : Nat) (P : Prog) (rs : List Nat) (bs : List Base) (a : St) (is : List PIns) : Bool :=
  (chk cap P rs bs a is).isSome

/-- The checker on one function body. A body that sets `retB` is checked with `checkFn`, which knows the
parameters; here it is rejected. -/
def checkP (cap : Nat) (P : Prog) (body : List PIns) : Bool :=
  match chk cap P (namesL body).1 (namesL body).2 St.init body with
  | some a => retOk [] a
  | none => false

/-- The checker on one function, its result included. -/
def checkFn (cap : Nat) (P : Prog) (fn : Fn) : Bool :=
  match chk cap P (namesL fn.body).1 (namesL fn.body).2 St.init fn.body with
  | some a => retOk fn.params a
  | none => false

/-! ## Running a program

The program has one heap. A function's run sees it through its frame: `σ` gives the place in the heap of
each place the function names, and `kd` the kind of each place (what the function's types say: whether a
write may go there and whether a write there may move memory). A function at depth `d` keeps its own
storage under a `fld d` step, so frames never share storage; a parameter's places are the caller's places
its argument points to. -/

def ElemKind.top : ElemKind := ⟨true, true⟩

structure Fr where
  d : Nat
  σ : Base → List CEl → Base × List CEl
  kd : Base → List CEl → ElemKind

/-- The frame of the program's entry function. -/
def Fr.entry : Fr := ⟨0, fun b c => (b, .fld 0 :: c), fun _ _ => ElemKind.top⟩

/-- The state as the frame sees it. -/
def vw (F : Fr) (s : CSt) : CSt := { s with h := s.h.view F.σ }

/-- A write the function makes at its place `(b, p)`: it happens only where the kind lets a write go (the
compiler's const check), it is a `Write` at the real place, and it moves nothing where what is there owns
nothing (a trivially destructible object). -/
def FW (F : Fr) (b : Base) (p : List CEl) (G G' : Heap) : Prop :=
  (F.kd b p).mutable = true ∧ Write (F.σ b p).1 (F.σ b p).2 G G' ∧ ((F.kd b p).owns = false → NoMove G G')

/-- Heap changes in sequence. -/
inductive Steps (R : Heap → Heap → Prop) : Heap → Heap → Prop
  | refl {h} : Steps R h h
  | step {h1 h2 h3} : R h1 h2 → Steps R h2 h3 → Steps R h1 h3

/-- A write a callee makes to its own storage, at any depth below the frame. -/
def Deep (d : Nat) (G G' : Heap) : Prop := ∃ b e p, d < e ∧ Write b (.fld e :: p) G G'

/-- One straight-line step of a function, on the program's heap. -/
inductive FStep (F : Fr) : CSt → Ins → CSt → Prop
  | bor {s r e cs} : EvC s e cs →
      FStep F s (.bor r e) { s with bor := upd s.bor r (cs.map fun c => (c.1, c.2, (s.h.view F.σ).addr c.1 c.2)) }
  | modify {s e cs b p h'} : EvC s e cs → (b, p) ∈ cs → FW F b p s.h h' → FStep F s (.modify e) { s with h := h' }
  | endScope {s b} : FStep F s (.endScope b) { s with alive := updB s.alive b false }
  | enterScope {s b} : FStep F s (.enterScope b) { s with alive := updB s.alive b true }
  | use {s r} : FStep F s (.use r) s
  | multi {s r es} : FStep F s (.multi r es) { s with bor := upd s.bor r (es.flatMap fun e => s.bor e.1) }
  | outFlow {s outs ins} : FStep F s (.outFlow outs ins)
      { s with bor := fun r => if outs.contains r then s.bor r ++ ins.flatMap s.bor else s.bor r }
  -- A co_await: the code that runs until the frame resumes writes only storage of its own, deeper than
  -- every place the frame names (the frames above it hold no mutable access to what this one borrows).
  | suspend {s h'} : Steps (Deep F.d) s.h h' → FStep F s .suspend { s with h := h' }

/-- What a parameter is bound to: the caller's place its argument points to, or one place per element. -/
inductive Bnd | ref (t : Base × List CEl) | many (ts : List (Base × List CEl))

/-- Binding an argument: the place is one the argument's expression may evaluate to. -/
inductive BindArg (s : CSt) : CArg → Par → Bnd → Prop
  | ref {e cs t k} : EvC s e cs → t ∈ cs → BindArg s (.ref e) (.ref k) (.ref t)
  | many {es ts ks} : All2 (fun e t => ∃ cs, EvC s e cs ∧ t ∈ cs) es ts → ts.length = ks.length →
      BindArg s (.many es) (.many ks) (.many ts)

inductive Binds (s : CSt) : List CArg → List Par → List Bnd → Prop
  | nil : Binds s [] [] []
  | cons {a as p ps b bs} : BindArg s a p b → Binds s as ps bs → Binds s (a :: as) (p :: ps) (b :: bs)

/-- The caller's place a callee place is at, if the callee reaches it through a parameter: for a reference,
below the argument's place; for a value holding several borrows, below element `k`'s place. The value itself
(the container of views) is the callee's own storage. -/
def Bnd.at : Bnd → List CEl → Option (Base × List CEl)
  | .ref t, c => some (t.1, t.2 ++ c)
  | .many ts, .elem k :: r => (ts[k]?).map fun t => (t.1, t.2 ++ r)
  | .many _, _ => none

def callAt (bs : List Bnd) : Base → List CEl → Option (Base × List CEl)
  | .param i, c => (bs[i]?).bind (·.at c)
  | _, _ => none

def Par.kindAt : Par → List CEl → ElemKind
  | .ref k, _ => k
  | .many ks, .elem k :: _ => (ks[k]?).getD ElemKind.top
  | .many _, _ => ElemKind.top

/-- The kind of a callee place, from its parameter types. -/
def parKind (ps : List Par) : Base → List CEl → ElemKind
  | .param i, c => ((ps[i]?).map (·.kindAt c)).getD ElemKind.top
  | _, _ => ElemKind.top

/-- The callee's frame. -/
def callFr (F : Fr) (ps : List Par) (bs : List Bnd) : Fr where
  d := F.d + 1
  σ b c := match callAt bs b c with
    | some t => F.σ t.1 t.2
    | none => (b, .fld (F.d + 1) :: c)
  kd := parKind ps

/-- A kind fits a place: a write may go there only if the place allows it, and where the place owns
nothing, so does the kind. -/
def KLe (k k' : ElemKind) : Prop := (k.mutable = true → k'.mutable = true) ∧ (k'.owns = false → k.owns = false)

/-- The call is well typed: each parameter's kind fits the caller's place it is bound to (a `T&` is bound
to a place of a non-const `T`; a parameter that owns nothing to a place that owns nothing). -/
def Typed (F : Fr) (ps : List Par) (bs : List Bnd) : Prop :=
  ∀ b c t, callAt bs b c = some t → KLe (parKind ps b c) (F.kd t.1 t.2)

/-- A place the callee's result points to, seen by the caller: the result's places are reached through the
callee's parameters, so each is a caller place (a callee that returned its own storage has no such run, and the
callee's check, `retOk`, rejects it). -/
def Lift (bs : List Bnd) (x y : Base × List CEl × Nat) : Prop :=
  ∃ i t, x.1 = .param i ∧ callAt bs (.param i) x.2.1 = some t ∧ y = (t.1, t.2, x.2.2)

/-- A run of a function body to its end, with the state it ends in. A call runs the callee's body in its own
frame, from no borrows, on the same heap. -/
inductive PRun (P : Prog) : Fr → CSt → List PIns → CSt → Prop
  | nil {F s} : PRun P F s [] s
  | ins {F s s' i is s''} : FStep F s i s' → PRun P F s' is s'' → PRun P F s (.ins i :: is) s''
  | call {F s f args bs is s1 s''} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PRun P (callFr F (P f).params bs) (CSt.init s.h) (P f).body s1 →
      PRun P F { s with h := s1.h } is s'' → PRun P F s (.call f args :: is) s''
  | icall {F s ps f args bs is s1 s''} : (P f).params = ps → Binds s args ps bs → Typed F ps bs →
      PRun P (callFr F ps bs) (CSt.init s.h) (P f).body s1 →
      PRun P F { s with h := s1.h } is s'' → PRun P F s (.icall ps args :: is) s''
  | callR {F s r f args bs is s1 ys s''} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PRun P (callFr F (P f).params bs) (CSt.init s.h) (P f).body s1 → All2 (Lift bs) (s1.bor retB) ys →
      PRun P F { s with h := s1.h, bor := upd s.bor r ys } is s'' → PRun P F s (.callR r f args :: is) s''
  | brT {F s t e is s1 s''} : PRun P F s t s1 → PRun P F s1 is s'' → PRun P F s (.br t e :: is) s''
  | brE {F s t e is s1 s''} : PRun P F s e s1 → PRun P F s1 is s'' → PRun P F s (.br t e :: is) s''
  | loopExit {F s b is s''} : PRun P F s is s'' → PRun P F s (.loop b :: is) s''
  | loopNext {F s b is s1 s''} : PRun P F s b s1 → PRun P F s1 (.loop b :: is) s'' →
      PRun P F s (.loop b :: is) s''

/-- Some run reaches a use of a dangling borrow, in the function or in any function it calls, at any depth. -/
inductive PBad (P : Prog) : Fr → CSt → List PIns → Prop
  | use {F s r x is} : x ∈ s.bor r → Dangles (vw F s) x → PBad P F s (.ins (.use r) :: is)
  | deref {F s i r os x is} : i.ex? = some ⟨.held r, os⟩ → x ∈ s.bor r → Dangles (vw F s) x →
      PBad P F s (.ins i :: is)
  | arg {F s f args r os x is} : ⟨.held r, os⟩ ∈ args.flatMap CArg.exs → x ∈ s.bor r → Dangles (vw F s) x →
      PBad P F s (.call f args :: is)
  | ins {F s s' i is} : FStep F s i s' → PBad P F s' is → PBad P F s (.ins i :: is)
  | callIn {F s f args bs is} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PBad P (callFr F (P f).params bs) (CSt.init s.h) (P f).body → PBad P F s (.call f args :: is)
  | call {F s f args bs is s1} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PRun P (callFr F (P f).params bs) (CSt.init s.h) (P f).body s1 →
      PBad P F { s with h := s1.h } is → PBad P F s (.call f args :: is)
  | argI {F s ps args r os x is} : ⟨.held r, os⟩ ∈ args.flatMap CArg.exs → x ∈ s.bor r → Dangles (vw F s) x →
      PBad P F s (.icall ps args :: is)
  | callInI {F s ps f args bs is} : (P f).params = ps → Binds s args ps bs → Typed F ps bs →
      PBad P (callFr F ps bs) (CSt.init s.h) (P f).body → PBad P F s (.icall ps args :: is)
  | callI {F s ps f args bs is s1} : (P f).params = ps → Binds s args ps bs → Typed F ps bs →
      PRun P (callFr F ps bs) (CSt.init s.h) (P f).body s1 →
      PBad P F { s with h := s1.h } is → PBad P F s (.icall ps args :: is)
  | argR {F s r' f args r os x is} : ⟨.held r, os⟩ ∈ args.flatMap CArg.exs → x ∈ s.bor r → Dangles (vw F s) x →
      PBad P F s (.callR r' f args :: is)
  | callInR {F s r f args bs is} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PBad P (callFr F (P f).params bs) (CSt.init s.h) (P f).body → PBad P F s (.callR r f args :: is)
  | callR {F s r f args bs is s1 ys} : Binds s args (P f).params bs → Typed F (P f).params bs →
      PRun P (callFr F (P f).params bs) (CSt.init s.h) (P f).body s1 → All2 (Lift bs) (s1.bor retB) ys →
      PBad P F { s with h := s1.h, bor := upd s.bor r ys } is → PBad P F s (.callR r f args :: is)
  | brT {F s t e is} : PBad P F s t → PBad P F s (.br t e :: is)
  | brE {F s t e is} : PBad P F s e → PBad P F s (.br t e :: is)
  | brTNext {F s t e is s1} : PRun P F s t s1 → PBad P F s1 is → PBad P F s (.br t e :: is)
  | brENext {F s t e is s1} : PRun P F s e s1 → PBad P F s1 is → PBad P F s (.br t e :: is)
  | loopIn {F s b is} : PBad P F s b → PBad P F s (.loop b :: is)
  | loopNext {F s b is s1} : PRun P F s b s1 → PBad P F s1 (.loop b :: is) → PBad P F s (.loop b :: is)
  | loopExit {F s b is} : PBad P F s is → PBad P F s (.loop b :: is)

/-! ## Frames whose picture is right

`FrOk F`: the frame's storage is at depth `d` or above it (a callee's own storage never holds a place
the frame names), and every write the frame may make moves, among its places, only what a write at the
place it named may move. With it every write is `Faithful`. -/

def Below (F : Fr) : Prop := ∀ b c, ∃ e r, e ≤ F.d ∧ (F.σ b c).2 = .fld e :: r

def Refl (F : Fr) : Prop := ∀ b p G G', FW F b p G G' → ∀ b' q,
  G'.addr (F.σ b' q).1 (F.σ b' q).2 ≠ G.addr (F.σ b' q).1 (F.σ b' q).2 → b' = b ∧ UnderBuf p q

structure FrOk (F : Fr) : Prop where
  below : Below F
  refl : Refl F

theorem FrOk.faithful {F} (hF : FrOk F) : Faithful F.σ (FW F) := by
  intro b p h h' hw
  refine ⟨fun b' q hn => ⟨Classical.byContradiction fun hne => ?_, rfl⟩,
    fun q hn => Classical.byContradiction fun hne => ?_⟩
  · obtain ⟨rfl, hu⟩ := hF.refl b p h h' hw b' q hne
    exact hn ⟨rfl, underBuf_prefix hu⟩
  · exact hn (hF.refl b p h h' hw b q hne).2

theorem entry_ok : FrOk Fr.entry := by
  refine ⟨fun b c => ⟨0, c, Nat.le_refl _, rfl⟩, fun b p G G' hw b' q hne => ?_⟩
  obtain ⟨hb, hu⟩ := write_moves hw.2.1 hne
  exact ⟨hb, (underBuf_cons_cancel hu).2⟩

/-- A write at a place of depth `e` moves nothing at depth `e'` ≠ `e`. -/
theorem depth_apart {b b' e e' p r G G'} (hw : Write b (.fld e :: p) G G') (hne : e ≠ e') :
    G'.addr b' (.fld e' :: r) = G.addr b' (.fld e' :: r) :=
  Classical.byContradiction fun h => hne (by
    have := (underBuf_cons_cancel (write_moves hw h).2).1; simpa using this)

/-- Code that writes only storage deeper than the frame moves nothing the frame names. -/
theorem deep_view {F} (hF : FrOk F) {G G'} (h : Steps (Deep F.d) G G') : NoMove (G.view F.σ) (G'.view F.σ) := by
  intro b q
  show G'.addr (F.σ b q).1 (F.σ b q).2 = G.addr (F.σ b q).1 (F.σ b q).2
  obtain ⟨e', r', he', hr'⟩ := hF.below b q
  rw [hr']
  induction h with
  | refl => rfl
  | step hd _ ih =>
    obtain ⟨b0, e, p, hlt, hw⟩ := hd
    rw [ih, depth_apart hw (by omega)]

theorem evC_vw {F s e cs} (h : EvC s e cs) : EvC (vw F s) e cs := by
  cases h with
  | place h => exact .place h
  | held h => exact .held h

theorem fstep_view {F s i s'} (hF : FrOk F) (h : FStep F s i s') : StepC (vw F s) i (vw F s') := by
  cases h with
  | bor he => exact .bor (evC_vw he)
  | modify he hm hw => exact .modify (evC_vw he) hm (hF.faithful _ _ _ _ hw)
  | endScope => exact .endScope
  | enterScope => exact .enterScope
  | use => exact .use
  | multi => exact .multi
  | outFlow => exact .outFlow
  | suspend hs => exact .suspend (deep_view hF hs)

/-! ## What a call does to the caller's heap -/

theorem Steps.trans {R h1 h2 h3} (a : Steps R h1 h2) (b : Steps R h2 h3) : Steps R h1 h3 := by
  induction a with
  | refl => exact b
  | step r _ ih => exact .step r (ih b)

theorem Steps.mono {R R' : Heap → Heap → Prop} (H : ∀ {a b}, R a b → R' a b) {h1 h2} (a : Steps R h1 h2) :
    Steps R' h1 h2 := by
  induction a with
  | refl => exact .refl
  | step r _ ih => exact .step (H r) ih

/-- One heap change while the frame runs: a write it makes, or one made in a callee's own storage. -/
def Eff (F : Fr) (G G' : Heap) : Prop := (∃ b p, FW F b p G G') ∨ Deep F.d G G'

theorem callσ_bound {F ps bs b c t} (h : callAt bs b c = some t) : (callFr F ps bs).σ b c = F.σ t.1 t.2 := by
  simp [callFr, h]

theorem callσ_own {F ps bs b c} (h : callAt bs b c = none) : (callFr F ps bs).σ b c = (b, .fld (F.d + 1) :: c) := by
  simp [callFr, h]

/-- What a callee does is, to its caller, a write the caller may make or one in a callee's storage. -/
theorem eff_lift {F ps bs G G'} (ht : Typed F ps bs) (h : Eff (callFr F ps bs) G G') : Eff F G G' := by
  rcases h with ⟨b, p, hm, hw, hn⟩ | ⟨b, e, p, he, hw⟩
  · cases hc : callAt bs b p with
    | none => exact .inr ⟨b, F.d + 1, p, Nat.lt_succ_self _, by rw [callσ_own hc] at hw; exact hw⟩
    | some t =>
      have hk := ht b p t hc
      exact .inl ⟨t.1, t.2, hk.1 hm, by rw [callσ_bound hc] at hw; exact hw, fun ho => hn (hk.2 ho)⟩
  · exact .inr ⟨b, e, p, Nat.lt_of_succ_lt he, hw⟩

theorem fstep_eff {F s i s'} (h : FStep F s i s') : Steps (Eff F) s.h s'.h := by
  cases h with
  | modify _ _ hw => exact .step (.inl ⟨_, _, hw⟩) .refl
  | suspend hs => exact hs.mono fun h => .inr h
  | _ => exact .refl

theorem prun_eff {P F s is s'} (h : PRun P F s is s') : Steps (Eff F) s.h s'.h := by
  induction h with
  | nil => exact .refl
  | ins hs _ ih => exact (fstep_eff hs).trans ih
  | call _ ht _ _ ih1 ih2 => exact (ih1.mono (eff_lift ht)).trans ih2
  | icall _ _ ht _ _ ih1 ih2 => exact (ih1.mono (eff_lift ht)).trans ih2
  | callR _ ht _ _ _ ih1 ih2 => exact (ih1.mono (eff_lift ht)).trans ih2
  | brT _ _ ih1 ih2 | brE _ _ ih1 ih2 | loopNext _ _ ih1 ih2 => exact ih1.trans ih2
  | loopExit _ ih => exact ih

/-! ## Arguments and their loans -/

theorem evalArgs_cons {cap a x xs p ps as} (h : evalArgs cap a (x :: xs) (p :: ps) = some as) :
    ∃ A As, as = A :: As ∧ evalArg cap a x p = some A ∧ evalArgs cap a xs ps = some As := by
  simp only [evalArgs] at h; split at h
  · rename_i A As h1 h2; simp only [Option.some.injEq] at h; exact ⟨A, As, h.symm, h1, h2⟩
  · cases h

theorem binds_get {cap a s} : ∀ {args ps bs as}, Binds s args ps bs → evalArgs cap a args ps = some as →
    ∀ {i : Nat} {bnd}, bs[i]? = some bnd → ∃ x p A, ps[i]? = some p ∧ as[i]? = some A ∧
      evalArg cap a x p = some A ∧ BindArg s x p bnd
  | _, _, _, _, .nil, _, _, _, h => by simp at h
  | _, _, _, _, .cons hb hbs, he, i, _, h => by
    obtain ⟨A, As, rfl, h1, h2⟩ := evalArgs_cons he
    cases i with
    | zero => simp only [List.getElem?_cons_zero, Option.some.injEq] at h ⊢; subst h; exact ⟨_, _, A, rfl, rfl, h1, hb⟩
    | succ i => simpa using binds_get hbs h2 (by simpa using h)

/-- The places a value's elements are bound to are inside the elements' loans (`Covers`), as `multiOk_apart`
needs. -/
theorem evalElems_sound {cap a F s} (hr : Rel cap a (vw F s)) : ∀ {es ks ts ls},
    All2 (fun e t => ∃ cs, EvC s e cs ∧ t ∈ cs) es ts → evalElems cap a es ks = some ls →
    Covers cap ls ts ∧ ls.map (·.1) = ks
  | [], [], [], ls, .nil, he => by simp only [evalElems, Option.some.injEq] at he; subst he; exact ⟨.nil, rfl⟩
  | [], _ :: _, _, _, .nil, he => by simp [evalElems] at he
  | _ :: _, [], _, _, _, he => by simp [evalElems] at he
  | e :: es, k :: ks, t :: ts, ls, .cons ⟨cs, hev, hm⟩ hall, he => by
    simp only [evalElems] at he; split at he
    · rename_i l ls' h1 h2
      simp only [Option.some.injEq] at he; subst he
      obtain ⟨L, hL, hb, hc⟩ := (evalA_sound hr h1 (evC_vw hev)).mem_right hm
      obtain ⟨hcv, hk⟩ := evalElems_sound hr hall h2
      exact ⟨.cons ⟨L, hL, hb.symm, hc⟩ hcv, by simp [hk]⟩
    · cases he

theorem evalArg_many {cap a es ks A} (h : evalArg cap a (.many es) (.many ks) = some A) :
    ∃ ls, evalElems cap a es ks = some ls ∧ multiOk ls = true ∧
      A = ⟨ls.any (·.1.mutable), ls.flatMap (·.2)⟩ := by
  simp only [evalArg] at h; split at h
  · rename_i ls hls; split at h
    · cases h; exact ⟨ls, hls, ‹_›, rfl⟩
    · cases h
  · cases h

/-- The place a callee reaches through an argument is below a place one of the argument's loans holds, and
a write there is allowed only through an argument that can write. -/
theorem bindArg_loan {cap a F s x p bnd A c t} (hr : Rel cap a (vw F s)) (he : evalArg cap a x p = some A)
    (hb : BindArg s x p bnd) (ht : bnd.at c = some t) :
    ((p.kindAt c).mutable = true → A.mutable = true) ∧
      ∃ L ∈ A.loans, ∃ p0 c0, L.base = t.1 ∧ ConcC cap L.els p0 ∧ t.2 = p0 ++ c0 := by
  cases hb with
  | @ref e cs t0 k hev hm =>
    simp only [evalArg, Option.map_eq_some_iff] at he
    obtain ⟨ls, hls, rfl⟩ := he
    simp only [Bnd.at, Option.some.injEq] at ht; subst ht
    obtain ⟨L, hL, hb, hc⟩ := (evalA_sound hr hls (evC_vw hev)).mem_right hm
    exact ⟨fun h => h, L, hL, t0.2, c, hb.symm, hc, rfl⟩
  | @many es ts ks hall hlen =>
    obtain ⟨ls, hls, -, rfl⟩ := evalArg_many he
    obtain ⟨hcv, hks⟩ := evalElems_sound hr hall hls
    match c, ht with
    | .elem k :: r, ht =>
      simp only [Bnd.at, Option.map_eq_some_iff] at ht
      obtain ⟨u, hu, rfl⟩ := ht
      obtain ⟨e, he', L, hL, hb, hc⟩ := hcv.get_right hu
      refine ⟨fun hm => ?_, L, List.mem_flatMap.2 ⟨e, List.mem_of_getElem? he', hL⟩, u.2, r, hb, hc, rfl⟩
      subst hks
      simp only [Par.kindAt, List.getElem?_map, he', Option.map_some, Option.getD_some] at hm
      exact List.any_eq_true.2 ⟨e, List.mem_of_getElem? he', hm⟩

theorem callAt_param {bs b c t} (h : callAt bs b c = some t) : ∃ i bnd, b = .param i ∧ bs[i]? = some bnd ∧ bnd.at c = some t := by
  match b, h with
  | .param i, h =>
    simp only [callAt, Option.bind_eq_some_iff] at h
    obtain ⟨bnd, h1, h2⟩ := h
    exact ⟨i, bnd, rfl, h1, h2⟩

theorem parKind_at {ps : List Par} {i p} (h : ps[i]? = some p) (c) : parKind ps (.param i) c = p.kindAt c := by
  simp [parKind, h]

theorem excl_contra {cap A B L L' p0 p0' u} (hc : (!A.mutable || noOv A B) = true) (hm : A.mutable = true)
    (hL : L ∈ A.loans) (hL' : L' ∈ B.loans) (hb : L.base = L'.base) (h1 : ConcC cap L.els p0)
    (h2 : ConcC cap L'.els p0') (hp : p0 <+: u) (hp' : p0' <+: u) : False := by
  simp only [hm, Bool.not_true, Bool.false_or, noOv, List.all_eq_true] at hc
  have hov := prefix_ov h1 h2 (List.prefix_or_prefix_of_prefix hp hp')
  have := hc L hL L' hL'
  simp [mayOv, hb, hov] at this

theorem underBuf_app_left {p c q : List CEl} (h : UnderBuf (p ++ c) q) : UnderBuf p q := by
  obtain ⟨m, k, n, rfl⟩ := h; exact ⟨c ++ m, k, n, by simp⟩

/-! ## The bridge: a call the caller's checker accepts gives the callee a right picture -/

section bridge
variable {cap : Nat} {a : St} {F : Fr} {s : CSt} {args : List CArg} {ps : List Par} {bs : List Bnd}
  {as : List Arg}

/-- The caller's places a callee's write moves are below a place a loan of an argument that can write holds. -/
theorem eff_caller (hF : FrOk F) (hr : Rel cap a (vw F s)) (he : evalArgs cap a args ps = some as)
    (hb : Binds s args ps bs) (ht : Typed F ps bs) {G G'} (h : Eff (callFr F ps bs) G G') {b' q}
    (hne : G'.addr (F.σ b' q).1 (F.σ b' q).2 ≠ G.addr (F.σ b' q).1 (F.σ b' q).2) :
    ∃ A ∈ as, A.mutable = true ∧ ∃ L ∈ A.loans, L.base = b' ∧ ∃ p0, ConcC cap L.els p0 ∧ UnderBuf p0 q := by
  obtain ⟨e', r', he', hr'⟩ := hF.below b' q
  rw [hr'] at hne
  rcases h with ⟨b, p, hm, hw, hn⟩ | ⟨b, e, p, hlt, hw⟩
  · cases hc : callAt bs b p with
    | none =>
      rw [callσ_own hc] at hw
      exact absurd (depth_apart hw (by omega)) hne
    | some t =>
      rw [callσ_bound hc] at hw
      have hk := ht b p t hc
      rw [← hr'] at hne
      obtain ⟨rfl, hu⟩ := hF.refl t.1 t.2 G G' ⟨hk.1 hm, hw, fun ho => hn (hk.2 ho)⟩ b' q hne
      obtain ⟨i, bnd, rfl, hbi, hat⟩ := callAt_param hc
      obtain ⟨x, p', A, hp, hA, hev, hba⟩ := binds_get hb he hbi
      obtain ⟨hmA, L, hL, p0, c0, hLb, hLc, ht2⟩ := bindArg_loan hr hev hba hat
      rw [ht2] at hu
      have hm' : (callFr F ps bs).kd (.param i) p = p'.kindAt p := parKind_at hp p
      exact ⟨A, List.mem_of_getElem? hA, hmA (hm' ▸ hm), L, hL, hLb, p0, hLc, underBuf_app_left hu⟩
  · exact absurd (depth_apart hw (by simp [callFr] at hlt; omega)) hne

/-- The caller's loans after the call: the ones rule 4 kept still point where they did. -/
theorem call_rel (hF : FrOk F) (hr : Rel cap a (vw F s)) (he : evalArgs cap a args ps = some as)
    (hb : Binds s args ps bs) (ht : Typed F ps bs) {G1} (hs : Steps (Eff (callFr F ps bs)) s.h G1) :
    Rel cap (kill a (callKill cap as)) (vw F { s with h := G1 }) := by
  refine ⟨hr.alive, fun r => All2.map_left (hr.bor r) fun {x y} ⟨h1, h2, h3⟩ => ⟨h1, h2, fun hv => ?_⟩⟩
  simp only [Bool.and_eq_true, Bool.not_eq_eq_eq_not, Bool.not_true] at hv
  obtain ⟨hal, had⟩ := h3 hv.1
  refine ⟨hal, ?_⟩
  show G1.addr (F.σ y.1 y.2.1).1 (F.σ y.1 y.2.1).2 = y.2.2
  have key : ∀ {G G'}, Steps (Eff (callFr F ps bs)) G G' →
      G.addr (F.σ y.1 y.2.1).1 (F.σ y.1 y.2.1).2 = y.2.2 → G'.addr (F.σ y.1 y.2.1).1 (F.σ y.1 y.2.1).2 = y.2.2 := by
    intro G G' hst
    induction hst with
    | refl => exact id
    | @step G2 G3 _ hR _ ih =>
      intro hG; apply ih
      refine Classical.byContradiction fun hne => ?_
      rw [← hG] at hne
      obtain ⟨A, hA, hmA, L, hL, hLb, p0, hc, hu⟩ := eff_caller hF hr he hb ht hR hne
      have hfl := under_flag_cap h2 hc hu
      apply Bool.false_ne_true; rw [← hv.2]
      simp only [callKill, List.any_eq_true, Bool.and_eq_true]
      refine ⟨A, hA, hmA, L, hL, ?_⟩
      simp only [flag, mayOv, Bool.and_eq_true, beq_iff_eq]
      exact ⟨⟨h1.symm.trans hLb.symm, hfl.1⟩, hfl.2⟩
  exact key hs had

/-- The bridge lemma. At a call the caller's checker accepts (rule 5 on the argument loans, the overlap rule
on each value holding several borrows, every argument's borrows valid in the caller's loan state), with the
call well typed, the callee's frame is right: every write the callee may make moves, among its places, only
what a write at the place it named may move. So the callee's parameters are as apart as it assumes, the
places reached through a value's elements stand where `Standing` says, and every write is `Faithful`. -/
theorem call_bridge (hF : FrOk F) (hr : Rel cap a (vw F s)) (he : evalArgs cap a args ps = some as)
    (hb : Binds s args ps bs) (ht : Typed F ps bs) (hok : callOk as = true ∨ noOwn ps = true) :
    FrOk (callFr F ps bs) := by
  refine ⟨fun b c => ?_, fun b p G G' hw b' q hne => ?_⟩
  · cases hc : callAt bs b c with
    | none => exact ⟨F.d + 1, c, Nat.le_refl _, by rw [callσ_own hc]⟩
    | some t =>
      obtain ⟨e, r, hle, hr'⟩ := hF.below t.1 t.2
      exact ⟨e, r, Nat.le_succ_of_le hle, by rw [callσ_bound hc]; exact hr'⟩
  obtain ⟨hm, hw', hn⟩ := hw
  by_cases ho : ((callFr F ps bs).kd b p).owns = false
  · exact absurd (hn ho _ _) hne
  cases hc : callAt bs b p with
  | none =>
    rw [callσ_own hc] at hw'
    cases hc' : callAt bs b' q with
    | none =>
      rw [callσ_own hc'] at hne
      obtain ⟨hb', hu⟩ := write_moves hw' hne
      exact ⟨hb', (underBuf_cons_cancel hu).2⟩
    | some t' =>
      rw [callσ_bound hc'] at hne
      obtain ⟨e', r', he', hr'⟩ := hF.below t'.1 t'.2
      rw [hr'] at hne
      exact absurd (depth_apart hw' (by omega)) hne
  | some t =>
    rw [callσ_bound hc] at hw'
    have hk := ht b p t hc
    have hwF : FW F t.1 t.2 G G' := ⟨hk.1 hm, hw', fun ho' => hn (hk.2 ho')⟩
    obtain ⟨i, bnd, rfl, hbi, hat⟩ := callAt_param hc
    obtain ⟨x, p', A, hp, hA, hev, hba⟩ := binds_get hb he hbi
    have hkp : (callFr F ps bs).kd (.param i) p = p'.kindAt p := parKind_at hp p
    obtain ⟨hmA, L, hL, p0, c0, hLb, hLc, ht2⟩ := bindArg_loan hr hev hba hat
    have hAm : A.mutable = true := hmA (hkp ▸ hm)
    cases hc' : callAt bs b' q with
    | none =>
      rw [callσ_own hc'] at hne
      obtain ⟨e, r, hle, hr'⟩ := hF.below t.1 t.2
      rw [hr'] at hw'
      exact absurd (depth_apart hw' (by omega)) hne
    | some t' =>
      rw [callσ_bound hc'] at hne
      obtain ⟨hbt, hu⟩ := hF.refl t.1 t.2 G G' hwF t'.1 t'.2 hne
      obtain ⟨j, bnd', rfl, hbj, hat'⟩ := callAt_param hc'
      obtain ⟨x', p'', B, hp', hB, hev', hba'⟩ := binds_get hb he hbj
      obtain ⟨-, L', hL', p0', c0', hLb', hLc', ht2'⟩ := bindArg_loan hr hev' hba' hat'
      by_cases hij : i = j
      · subst hij
        rw [hbi] at hbj; cases hbj
        refine ⟨rfl, ?_⟩
        cases bnd with
        | ref t0 =>
          simp only [Bnd.at, Option.some.injEq] at hat hat'; subst hat; subst hat'
          exact underBuf_cancel hu
        | many ts =>
          match p, q, hat, hat' with
          | .elem k :: r, .elem k' :: r', hat, hat' =>
            simp only [Bnd.at, Option.map_eq_some_iff] at hat hat'
            obtain ⟨u, hu1, rfl⟩ := hat
            obtain ⟨u', hu1', rfl⟩ := hat'
            by_cases hkk : k = k'
            · subst hkk; rw [hu1] at hu1'; cases hu1'
              exact underBuf_cons (underBuf_cancel hu)
            · exfalso
              cases hba with
              | @many es _ ks hall _ =>
                -- Two different elements: the overlap rule, checked when the value was built, keeps the
                -- element written through (which may move memory) apart from the other one.
                obtain ⟨ls, hls, hmo, -⟩ := evalArg_many hev
                obtain ⟨hcv, hks⟩ := evalElems_sound hr hall hls
                obtain ⟨e, he1, -⟩ := hcv.get_right hu1
                subst hks
                simp only [Par.kindAt, List.getElem?_map, he1, Option.map_some, Option.getD_some] at hkp
                rw [hkp] at hm ho
                exact multiOk_apart hmo hcv k k' e u u' hkk he1
                  (by simp only [ElemKind.moves, hm, Bool.true_and]; simpa using ho) hu1 hu1' hbt.symm
                  (List.prefix_or_prefix_of_prefix ((List.prefix_append _ r).trans (underBuf_prefix hu))
                    (List.prefix_append _ r'))
      · exfalso
        rcases hok with hok | hno
        · have hc5 := callOk_get hok hA hB hij
          rw [ht2] at hu; rw [ht2'] at hu
          exact excl_contra hc5 hAm hL hL' (hLb.trans (hbt.symm.trans hLb'.symm)) hLc hLc'
            ((List.prefix_append p0 c0).trans (underBuf_prefix hu))
            (List.prefix_append p0' c0')
        · -- A signature whose parameters own nothing: a write through one moves nothing, so rule 5 is not needed.
          apply ho; rw [hkp]
          have := List.all_eq_true.1 hno p' (List.mem_of_getElem? hp)
          cases p' with
          | ref k => simpa [Par.kindAt, noOwn] using this
          | many _ => simp [noOwn] at this
/-- The bridge in the terms of `callee_sound`: at an accepted, well-typed call, the callee's picture of its
places is `Faithful` for every write it may make. -/
theorem call_faithful (hF : FrOk F) (hr : Rel cap a (vw F s)) (he : evalArgs cap a args ps = some as)
    (hb : Binds s args ps bs) (ht : Typed F ps bs) (hok : callOk as = true ∨ noOwn ps = true) :
    Faithful (callFr F ps bs).σ (FW (callFr F ps bs)) :=
  (call_bridge hF hr he hb ht hok).faithful
end bridge

/-! ## The whole program -/

theorem chk_cons {cap P rs bs a a' i is} (h : chk cap P rs bs a (i :: is) = some a') :
    ∃ a1, chk1 cap P rs bs a i = some a1 ∧ chk cap P rs bs a1 is = some a' := by
  simp only [chk] at h; split at h
  · exact ⟨_, ‹_›, h⟩
  · cases h

theorem runP_cons {cap P rs bs a i is} (h : runP cap P rs bs a (i :: is) = true) :
    ∃ a', chk1 cap P rs bs a i = some a' ∧ runP cap P rs bs a' is = true := by
  simp only [runP, Option.isSome_iff_exists] at h
  obtain ⟨a', h⟩ := h
  obtain ⟨a1, h1, h2⟩ := chk_cons h
  exact ⟨a1, h1, by simp [runP, h2]⟩

theorem chk1_call (cap P rs bs a f args) : chk1 cap P rs bs a (.call f args) = stepP cap P a (.call f args) := by
  simp [chk1]

theorem chk1_ins {cap P rs bs a a' i} (h : chk1 cap P rs bs a (.ins i) = some a') :
    insOk rs bs i = true ∧ stepP cap P a (.ins i) = some a' := by
  simp only [chk1] at h; split at h
  · exact ⟨‹_›, h⟩
  · cases h

theorem chk1_br {cap P rs bs a a' t e} (h : chk1 cap P rs bs a (.br t e) = some a') :
    ∃ x y, chk cap P rs bs a t = some x ∧ chk cap P rs bs a e = some y ∧ a' = join x y := by
  simp only [chk1] at h; split at h
  · cases h; exact ⟨_, _, ‹_›, ‹_›, rfl⟩
  · cases h

theorem chk1_loop {cap P rs bs a a' b} (h : chk1 cap P rs bs a (.loop b) = some a') :
    iterFix rs bs (fun x => chk cap P rs bs x b) loopFuel a = some a' := by
  simp only [chk1] at h; exact h

theorem retStep_dom {cap rs bs r a as} (hd : Dom rs bs a) (hr : rs.contains r = true) : Dom rs bs (retStep cap r a as) := by
  simp only [List.contains_iff_mem] at hr
  exact ⟨fun r' hr' => by simp only [retStep, upd]; rw [if_neg (by rintro rfl; exact hr' hr)]; exact hd.1 r' hr', hd.2⟩

theorem chk1_callR {cap P rs bs a a' r f args} (h : chk1 cap P rs bs a (.callR r f args) = some a') :
    rs.contains r = true ∧ ∃ a1 as, stepP cap P a (.call f args) = some a1 ∧
      evalArgs cap a args (P f).params = some as ∧ a' = retStep cap r a1 as := by
  simp only [chk1] at h; split at h
  · rename_i hrs; refine ⟨hrs, ?_⟩; split at h
    · rename_i a1 as h1 h2; cases h; exact ⟨a1, as, h1, h2, rfl⟩
    · cases h
  · cases h

theorem stepP_ins {cap P a a' i} (h : stepP cap P a (.ins i) = some a') :
    stepA cap (flag cap) multiOk a i = some a' := h

theorem stepI_spec {cap ps a a' args} (h : stepI cap ps a args = some a') :
    ∃ as, evalArgs cap a args ps = some as ∧ (callOk as = true ∨ noOwn ps = true) ∧ a' = kill a (callKill cap as) := by
  simp only [stepI] at h; split at h
  · rename_i as hev; split at h
    · rename_i hc; simp only [Option.some.injEq, Bool.or_eq_true] at h hc
      exact ⟨as, hev, hc, h.symm⟩
    · cases h
  · cases h

theorem chk1_icall (cap P rs bs a ps args) : chk1 cap P rs bs a (.icall ps args) = stepI cap ps a args := by
  simp [chk1]


/-- An indirect call (a function pointer, a virtual function, a `std::function`) is checked from the signature
alone, and that is enough: at a call the step accepts, the frame of every function with that signature is right. -/
theorem icall_bridge {cap a a' F s ps args bs} {P : Prog} {f : Nat} (hF : FrOk F) (hr : Rel cap a (vw F s))
    (hs : stepI cap ps a args = some a') (hf : (P f).params = ps) (hb : Binds s args (P f).params bs)
    (ht : Typed F (P f).params bs) : FrOk (callFr F (P f).params bs) := by
  obtain ⟨as, hev, hok, -⟩ := stepI_spec hs
  subst hf
  exact call_bridge hF hr hev hb ht hok
theorem stepP_call {cap P a a' f args} (h : stepP cap P a (.call f args) = some a') :
    ∃ as, evalArgs cap a args (P f).params = some as ∧ callOk as = true ∧ a' = kill a (callKill cap as) := by
  simp only [stepP] at h; split at h
  · rename_i as hev; split at h
    · rename_i hc; simp only [Option.some.injEq] at h
      exact ⟨as, hev, hc, h.symm⟩
    · cases h
  · cases h

theorem evalElems_ex {cap a} : ∀ {es ks ls}, evalElems cap a es ks = some ls → ∀ e ∈ es, ∃ l, evalA cap a e = some l
  | [], _, _, _, _, he => by simp at he
  | _ :: _, [], _, h, _, _ => by simp [evalElems] at h
  | e :: es, k :: ks, ls, h, e', he' => by
    simp only [evalElems] at h; split at h
    · rename_i l ls' h1 h2
      rcases List.mem_cons.1 he' with rfl | he'
      · exact ⟨_, h1⟩
      · exact evalElems_ex h2 e' he'
    · cases h

theorem evalArgs_ex {cap a} : ∀ {args ps as}, evalArgs cap a args ps = some as →
    ∀ e ∈ args.flatMap CArg.exs, ∃ l, evalA cap a e = some l
  | [], _, _, _, e, he => by simp at he
  | x :: xs, [], _, h, _, _ => by simp [evalArgs] at h
  | x :: xs, p :: ps, as, h, e, he => by
    obtain ⟨A, As, -, h1, h2⟩ := evalArgs_cons h
    simp only [List.flatMap_cons, List.mem_append] at he
    rcases he with he | he
    · match x, p, h1 with
      | .ref e0, .ref _, h1 =>
        simp only [CArg.exs, List.mem_singleton] at he; subst he
        simp only [evalArg, Option.map_eq_some_iff] at h1
        obtain ⟨l, hl, -⟩ := h1; exact ⟨l, hl⟩
      | .many es, .many _, h1 =>
        obtain ⟨ls, hls, -, -⟩ := evalArg_many h1
        exact evalElems_ex hls e he
      | .ref _, .many _, h1 | .many _, .ref _, h1 => simp [evalArg] at h1
    · exact evalArgs_ex h2 e he

theorem held_valid {cap a r os l} (h : evalA cap a ⟨.held r, os⟩ = some l) : (a.bor r).all (·.2) = true := by
  simp only [evalA] at h; split at h
  · assumption
  · cases h

/-! ### Monotone at a call -/

theorem evalElems_mono {cap a0 a} (hle : Le a0 a) : ∀ {es ks ls}, evalElems cap a es ks = some ls →
    ∃ ls0, evalElems cap a0 es ks = some ls0 ∧ All2 (fun e0 e => e0.1 = e.1 ∧ ∀ L ∈ e0.2, L ∈ e.2) ls0 ls
  | [], [], ls, h => by simp only [evalElems, Option.some.injEq] at h; subst h; exact ⟨[], rfl, .nil⟩
  | [], _ :: _, _, h => by simp [evalElems] at h
  | _ :: _, [], _, h => by simp [evalElems] at h
  | e :: es, k :: ks, ls, h => by
    simp only [evalElems] at h; split at h
    · rename_i l ls' h1 h2
      simp only [Option.some.injEq] at h; subst h
      obtain ⟨l0, h1', hs⟩ := evalA_mono hle h1
      obtain ⟨ls0, h2', hall⟩ := evalElems_mono hle h2
      exact ⟨(k, l0) :: ls0, by simp [evalElems, h1', h2'], .cons ⟨rfl, hs⟩ hall⟩
    · cases h

theorem All2.any_eq {α β} {R : α → β → Prop} {f : α → Bool} {g : β → Bool} (H : ∀ x y, R x y → f x = g y) :
    ∀ {l1 l2}, All2 R l1 l2 → l1.any f = l2.any g
  | _, _, .nil => rfl
  | _, _, .cons h hs => by simp only [List.any_cons, H _ _ h, All2.any_eq H hs]

theorem evalArg_mono {cap a0 a} (hle : Le a0 a) {x p A} (h : evalArg cap a x p = some A) :
    ∃ A0, evalArg cap a0 x p = some A0 ∧ ArgLe A0 A := by
  match x, p, h with
  | .ref e, .ref k, h =>
    simp only [evalArg, Option.map_eq_some_iff] at h
    obtain ⟨ls, hls, rfl⟩ := h
    obtain ⟨ls0, h0, hs⟩ := evalA_mono hle hls
    exact ⟨⟨k.mutable, ls0⟩, by simp [evalArg, h0], rfl, hs⟩
  | .many es, .many ks, h =>
    obtain ⟨ls, hls, hmo, rfl⟩ := evalArg_many h
    obtain ⟨ls0, h0, hall⟩ := evalElems_mono hle hls
    refine ⟨⟨ls0.any (·.1.mutable), ls0.flatMap (·.2)⟩, by simp [evalArg, h0, multiOk_mono hall hmo],
      All2.any_eq (fun _ _ h => by simp [h.1]) hall, fun L hL => ?_⟩
    obtain ⟨e0, he0, hL⟩ := List.mem_flatMap.1 hL
    obtain ⟨e, he, h1, h2⟩ := hall.mem_left' he0
    exact List.mem_flatMap.2 ⟨e, he, h2 L hL⟩
  | .ref _, .many _, h | .many _, .ref _, h => simp [evalArg] at h

theorem evalArgs_mono {cap a0 a} (hle : Le a0 a) : ∀ {args ps as}, evalArgs cap a args ps = some as →
    ∃ as0, evalArgs cap a0 args ps = some as0 ∧ All2 ArgLe as0 as
  | [], [], as, h => by simp only [evalArgs, Option.some.injEq] at h; subst h; exact ⟨[], rfl, .nil⟩
  | [], _ :: _, _, h => by simp [evalArgs] at h
  | _ :: _, [], _, h => by simp [evalArgs] at h
  | x :: xs, p :: ps, as, h => by
    obtain ⟨A, As, rfl, h1, h2⟩ := evalArgs_cons h
    obtain ⟨A0, h1', hA⟩ := evalArg_mono hle h1
    obtain ⟨As0, h2', hAs⟩ := evalArgs_mono hle h2
    exact ⟨A0 :: As0, by simp [evalArgs, h1', h2'], .cons hA hAs⟩

theorem callKill_mono {cap as0 as} (h : All2 ArgLe as0 as) (Q : Loan) (hk : callKill cap as0 Q = true) :
    callKill cap as Q = true := by
  simp only [callKill, List.any_eq_true, Bool.and_eq_true] at hk ⊢
  obtain ⟨A0, hA0, hm, P, hP, hf⟩ := hk
  obtain ⟨A, hA, hle⟩ := h.mem_left' hA0
  exact ⟨A, hA, hle.1 ▸ hm, P, hle.2 P hP, hf⟩

theorem stepP_call_mono {cap P a0 a a' f args} (hle : Le a0 a) (h : stepP cap P a (.call f args) = some a') :
    ∃ as0, evalArgs cap a0 args (P f).params = some as0 ∧ callOk as0 = true ∧
      Le (kill a0 (callKill cap as0)) a' := by
  obtain ⟨as, hev, hok, rfl⟩ := stepP_call h
  obtain ⟨as0, h0, hall⟩ := evalArgs_mono hle hev
  exact ⟨as0, h0, callOk_mono hall hok, kill_mono hle (callKill_mono hall)⟩

theorem stepI_mono {cap ps a0 a a' args} (hle : Le a0 a) (h : stepI cap ps a args = some a') :
    ∃ as0, evalArgs cap a0 args ps = some as0 ∧ (callOk as0 = true ∨ noOwn ps = true) ∧
      Le (kill a0 (callKill cap as0)) a' := by
  obtain ⟨as, hev, hok, rfl⟩ := stepI_spec h
  obtain ⟨as0, h0, hall⟩ := evalArgs_mono hle hev
  exact ⟨as0, h0, hok.imp (callOk_mono hall) id, kill_mono hle (callKill_mono hall)⟩

/-! ### Control flow -/

/-- The checker stays in its domain. -/
theorem chk_dom {cap P rs bs} : ∀ {is a a'}, Dom rs bs a → chk cap P rs bs a is = some a' → Dom rs bs a'
  | [], a, a', hd, h => by simp only [chk, Option.some.injEq] at h; subst h; exact hd
  | i :: is, a, a', hd, h => by
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    refine chk_dom ?_ h2
    match i, h1 with
    | .ins j, h1 =>
      obtain ⟨hi, hs⟩ := chk1_ins h1
      exact stepA_dom hd hi (stepP_ins hs)
    | .call f args, h1 =>
      rw [chk1_call] at h1
      obtain ⟨as, -, -, rfl⟩ := stepP_call h1
      exact kill_dom hd
    | .icall ps args, h1 =>
      rw [chk1_icall] at h1
      obtain ⟨as, -, -, rfl⟩ := stepI_spec h1
      exact kill_dom hd
    | .callR r f args, h1 =>
      obtain ⟨hrs, a2, as, hs2, -, rfl⟩ := chk1_callR h1
      obtain ⟨as', -, -, rfl⟩ := stepP_call hs2
      exact retStep_dom (kill_dom hd) hrs
    | .br t e, h1 =>
      obtain ⟨x, y, hx, hy, rfl⟩ := chk1_br h1
      exact join_dom (chk_dom hd hx) (chk_dom hd hy)
    | .loop b, h1 =>
      exact (iterFix_spec (fun x y hx hy => chk_dom hx hy) hd (chk1_loop h1)).2.1

/-- The checker's state, and the state of the path a run takes: the second is below the first and is related
to the run's state by `Rel`, as in the straight-line proof. -/
def RelJ (cap : Nat) (a : St) (s : CSt) : Prop := ∃ a0, Le a0 a ∧ Rel cap a0 s

theorem RelJ.up {cap a a' s} (h : RelJ cap a s) (hl : Le a a') : RelJ cap a' s :=
  let ⟨a0, h1, h2⟩ := h; ⟨a0, h1.trans hl, h2⟩

theorem relJ_init (cap s) (h : ∀ r, s.bor r = []) (ha : ∀ b, s.alive b = true) : RelJ cap St.init s :=
  ⟨St.init, Le.refl _, ⟨fun b => by simp [ha b, St.init], fun r => by rw [h r]; exact .nil⟩⟩

/-- A loop's head state is a fixpoint the body keeps. -/
theorem loop_inv {cap P rs bs a inv b} (hd : Dom rs bs a)
    (h : iterFix rs bs (fun x => chk cap P rs bs x b) loopFuel a = some inv) :
    Le a inv ∧ Dom rs bs inv ∧ ∃ p, chk cap P rs bs inv b = some p ∧ Le p inv ∧
      chk1 cap P rs bs inv (.loop b) = some inv := by
  obtain ⟨h1, h2, p, hp, hl⟩ := iterFix_spec (fun x y hx hy => chk_dom hx hy) hd h
  exact ⟨h1, h2, p, hp, leOn_le (chk_dom h2 hp) hl, iterFix_at (by decide) hp hl⟩

theorem checkFn_chk {cap P fn} (h : checkFn cap P fn = true) :
    ∃ a, chk cap P (namesL fn.body).1 (namesL fn.body).2 St.init fn.body = some a ∧ retOk fn.params a = true := by
  simp only [checkFn] at h; split at h
  · exact ⟨_, ‹_›, h⟩
  · cases h

/-- A body that passes `checkP` sets no result, so it passes `checkFn` with any parameters. -/
theorem checkFn_of_checkP {cap P fn} (h : checkP cap P fn.body = true) : checkFn cap P fn = true := by
  simp only [checkP] at h; simp only [checkFn]; split at h
  · rename_i a ha
    simp only [retOk, List.all_eq_true] at h ⊢
    intro x hx; have := h x hx; simp only [Bool.and_eq_true] at this ⊢
    refine ⟨this.1, ?_⟩; have h2 := this.2; split at h2 <;> simp at h2
  · cases h

/-- The caller's side of a returned borrow. The callee's result points only into what its reference parameters
are bound to (`retOk`, checked by the callee), so each place is below a loan of an argument, and is valid when the
call returns; the caller's `r` holds those loans extended by `**`. -/
theorem callR_rel {cap P F s f r args bs s1 ys a0 a a1 as ac} (hF : FrOk F) (hle : Le a0 a)
    (hr0 : Rel cap a0 (vw F s)) (hs : stepP cap P a (.call f args) = some a1)
    (hev : evalArgs cap a args (P f).params = some as) (hbd : Binds s args (P f).params bs)
    (ht : Typed F (P f).params bs) (heff : Steps (Eff (callFr F (P f).params bs)) s.h s1.h)
    (hc : RelJ cap ac (vw (callFr F (P f).params bs) s1)) (hret : retOk (P f).params ac = true)
    (hl : All2 (Lift bs) (s1.bor retB) ys) :
    RelJ cap (retStep cap r a1 as) (vw F { s with h := s1.h, bor := upd s.bor r ys }) := by
  obtain ⟨as', hev', -, rfl⟩ := stepP_call hs
  rw [hev] at hev'; cases hev'
  obtain ⟨as0, hev0, hall⟩ := evalArgs_mono hle hev
  have hrel := call_rel hF hr0 hev0 hbd ht heff
  obtain ⟨c0, hcle, hcr⟩ := hc
  -- Each place of the result, with a loan of the arguments that covers it.
  have key : ∀ {xs ys'}, All2 (Lift bs) xs ys' → (∀ x ∈ xs, x ∈ s1.bor retB) →
      ∃ l0, All2 (LoanRel cap (vw F { s with h := s1.h, bor := upd s.bor r ys })) l0 ys' ∧
        LeL l0 ((retStep cap r (kill a (callKill cap as)) as).bor r) := by
    intro xs ys' hxs hin
    induction hxs with
    | nil => exact ⟨[], .nil, fun _ h => by cases h⟩
    | @cons x y xs' ys'' hxy _ ih =>
      obtain ⟨l0, h1, h2⟩ := ih (fun z hz => hin z (List.mem_cons_of_mem _ hz))
      obtain ⟨i, t, hxi, hcall, rfl⟩ := hxy
      -- the callee's loan for `x` is valid, so `x` is in scope and has not moved in the callee's view
      obtain ⟨l, hl', hlr⟩ := (hcr.bor retB).mem_right (hin x (List.mem_cons_self ..))
      obtain ⟨l', hl'', -, hfl⟩ := hcle.bor retB l hl'
      have hv : l'.2 = true := by
        have := List.all_eq_true.1 hret l' hl''; simp only [Bool.and_eq_true] at this; exact this.1
      have haddr := (hlr.2.2 (hfl hv)).2
      obtain ⟨i', bnd, hii, hbi, hat⟩ := callAt_param hcall
      cases hii
      obtain ⟨xa, p, A, -, hA, heA, hba⟩ := binds_get hbd hev0 hbi
      obtain ⟨-, L, hL, p0, c0', hLb, hLc, ht2⟩ := bindArg_loan hr0 heA hba hat
      obtain ⟨A', hA', hAA⟩ := hall.get_left hA
      refine ⟨(Op.call.apply cap L, !a0.dead L.base) :: l0, .cons ⟨?_, ?_, fun hd => ⟨?_, ?_⟩⟩ h1, ?_⟩
      · rw [apply_base]; exact hLb.symm
      · show ConcC cap (ext cap L .any).els t.2
        rw [ht2]; exact ext_sound (conc_one_any c0') hLc
      · show s.alive t.1 = true
        exact (hr0.alive t.1).trans (by rw [← hLb]; exact hd)
      · show s1.h.addr (F.σ t.1 t.2).1 (F.σ t.1 t.2).2 = x.2.2
        rw [← callσ_bound (F := F) (ps := (P f).params) hcall, ← hxi]; exact haddr
      · intro z hz
        rcases List.mem_cons.1 hz with rfl | hz
        · refine ⟨(Op.call.apply cap L, !a.dead L.base), ?_, rfl, fun h => ?_⟩
          · simp only [retStep, upd, ite_true, kill]
            exact List.mem_map.2 ⟨L, List.mem_flatMap.2 ⟨A', List.mem_of_getElem? hA', hAA.2 L hL⟩, rfl⟩
          · simp only [Bool.not_eq_true'] at h ⊢
            cases hd : a0.dead L.base
            · rfl
            · rw [hle.dead _ hd] at h; cases h
        · exact h2 z hz
  obtain ⟨l0, hl0, hle0⟩ := key hl (fun _ => id)
  refine ⟨{ kill a0 (callKill cap as0) with bor := upd (kill a0 (callKill cap as0)).bor r l0 }, ⟨fun r' => ?_, ?_⟩,
    ⟨hrel.alive, fun r' => ?_⟩⟩
  · simp only [upd]; split
    · rename_i he; subst he; simpa [retStep, upd] using hle0
    · rename_i hne; simpa [retStep, upd, hne] using (kill_mono (p0 := callKill cap as0) (p := callKill cap as) hle (callKill_mono hall)).bor r'
  · exact (kill_mono (p0 := callKill cap as0) (p := callKill cap as) hle (callKill_mono hall)).dead
  · show All2 _ (upd _ r l0 r') (upd s.bor r ys r')
    simp only [upd]; split
    · exact hl0
    · exact (hrel.bor r').imp fun h => h
/-- A run of a body the checker accepts ends in a state related to the checker's. -/
theorem prun_sound {cap P} (hP : ∀ f, checkFn cap P (P f) = true) {F s is s''} (h : PRun P F s is s'') :
    ∀ {rs bs a a'}, FrOk F → RelJ cap a (vw F s) → Dom rs bs a → chk cap P rs bs a is = some a' →
      RelJ cap a' (vw F s'') := by
  induction h with
  | nil => intro rs bs a a' _ hr _ h; simp only [chk, Option.some.injEq] at h; subst h; exact hr
  | ins hs _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hi, h1⟩ := chk1_ins h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨a0', h0, hle'⟩ := stepA_mono hle (stepP_ins h1)
    exact ih hF ⟨a0', hle', step_pres hr0 h0 (fstep_view hF hs)⟩ (stepA_dom hd hi (stepP_ins h1)) h2
  | @call F s f args bs is s1 s'' hbd ht hrun1 _ _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    rw [chk1_call] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, -, hle'⟩ := stepP_call_mono hle h1
    obtain ⟨as, -, -, rfl⟩ := stepP_call h1
    exact ih hF ⟨_, hle', call_rel hF hr0 hev0 hbd ht (prun_eff (s := CSt.init s.h) hrun1)⟩ (kill_dom hd) h2
  | @icall F s ps f args bs is s1 s'' _ hbd ht hrun1 _ _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    rw [chk1_icall] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, -, hle'⟩ := stepI_mono hle h1
    obtain ⟨as, -, -, rfl⟩ := stepI_spec h1
    exact ih hF ⟨_, hle', call_rel hF hr0 hev0 hbd ht (prun_eff (s := CSt.init s.h) hrun1)⟩ (kill_dom hd) h2
  | @callR F s r f args bs is s1 ys s'' hbd ht hrun1 hl _ ih1 ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hrs, a2, as, hs, hev, rfl⟩ := chk1_callR h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, hok0, -⟩ := stepP_call_mono hle hs
    obtain ⟨ac, hc, hret⟩ := checkFn_chk (hP f)
    have hcF := call_bridge hF hr0 hev0 hbd ht (.inl hok0)
    have hcr := ih1 hcF (relJ_init cap _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc
    obtain ⟨as', -, -, rfl⟩ := stepP_call hs
    exact ih hF (callR_rel hF hle hr0 hs hev hbd ht (prun_eff (s := CSt.init s.h) hrun1) hcr hret hl)
      (retStep_dom (kill_dom hd) hrs) h2
  | brT _ _ iht ih | brE _ _ iht ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨x, y, hx, hy, rfl⟩ := chk1_br h1
    first
    | exact ih hF ((iht hF hr hd hx).up (le_join_left _ _)) (join_dom (chk_dom hd hx) (chk_dom hd hy)) h2
    | exact ih hF ((iht hF hr hd hy).up (le_join_right _ _)) (join_dom (chk_dom hd hx) (chk_dom hd hy)) h2
  | loopExit _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hl, hdi, -⟩ := loop_inv hd (chk1_loop h1)
    exact ih hF (hr.up hl) hdi h2
  | loopNext _ _ ihb ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hl, hdi, p, hp, hpl, hfix⟩ := loop_inv hd (chk1_loop h1)
    exact ih hF ((ihb hF (hr.up hl) hdi hp).up hpl) hdi (by simp only [chk, hfix]; exact h2)

theorem chk_valid {a0 a r} (hle : Le a0 a) (h : (a.bor r).all (·.2) = true) : (a0.bor r).all (·.2) = true :=
  (hle.bor r).valid h

theorem prog_run_sound {cap P} (hP : ∀ f, checkFn cap P (P f) = true) {F s is} (hb : PBad P F s is) :
    ∀ {rs bs a a'}, FrOk F → RelJ cap a (vw F s) → Dom rs bs a → chk cap P rs bs a is = some a' → False := by
  induction hb with
  | use hx hd =>
    intro rs bs a a' _ hr _ h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    have ha := stepP_ins (chk1_ins h1).2
    obtain ⟨a0, hle, hr0⟩ := hr
    simp only [stepA] at ha; split at ha
    · exact valid_safe hr0 (chk_valid hle ‹_›) hx hd
    · cases ha
  | deref hi hx hd =>
    intro rs bs a a' _ hr _ h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    obtain ⟨ls, hls⟩ := step_eval (stepP_ins (chk1_ins h1).2) hi
    obtain ⟨a0, hle, hr0⟩ := hr
    exact valid_safe hr0 (chk_valid hle (held_valid hls)) hx hd
  | arg hm hx hd =>
    intro rs bs a a' _ hr _ h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    rw [chk1_call] at h1
    obtain ⟨as, hev, -, -⟩ := stepP_call h1
    obtain ⟨l, hl⟩ := evalArgs_ex hev _ hm
    obtain ⟨a0, hle, hr0⟩ := hr
    exact valid_safe hr0 (chk_valid hle (held_valid hl)) hx hd
  | ins hs _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hi, h1⟩ := chk1_ins h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨a0', h0, hle'⟩ := stepA_mono hle (stepP_ins h1)
    exact ih hF ⟨a0', hle', step_pres hr0 h0 (fstep_view hF hs)⟩ (stepA_dom hd hi (stepP_ins h1)) h2
  | @callIn F s f args bs is hbd ht _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    rw [chk1_call] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, hok0, -⟩ := stepP_call_mono hle h1
    obtain ⟨a'', hc, -⟩ := checkFn_chk (hP f)
    exact ih (call_bridge hF hr0 hev0 hbd ht (.inl hok0)) (relJ_init cap _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc
  | @call F s f args bs is s1 hbd ht hrun1 _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    rw [chk1_call] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, -, hle'⟩ := stepP_call_mono hle h1
    obtain ⟨as, -, -, rfl⟩ := stepP_call h1
    exact ih hF ⟨_, hle', call_rel hF hr0 hev0 hbd ht (prun_eff (s := CSt.init s.h) hrun1)⟩ (kill_dom hd) h2
  | argI hm hx hd =>
    intro rs bs a a' _ hr _ h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    rw [chk1_icall] at h1
    obtain ⟨as, hev, -, -⟩ := stepI_spec h1
    obtain ⟨l, hl⟩ := evalArgs_ex hev _ hm
    obtain ⟨a0, hle, hr0⟩ := hr
    exact valid_safe hr0 (chk_valid hle (held_valid hl)) hx hd
  | @callInI F s ps f args bs is hf hbd ht _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    rw [chk1_icall] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, hok0, -⟩ := stepI_mono hle h1
    obtain ⟨a'', hc, -⟩ := checkFn_chk (hP f)
    -- The callee is whichever function the pointer holds: any function of the program with this signature.
    subst hf
    exact ih (call_bridge hF hr0 hev0 hbd ht hok0) (relJ_init cap _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc
  | @callI F s ps f args bs is s1 _ hbd ht hrun1 _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    rw [chk1_icall] at h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, -, hle'⟩ := stepI_mono hle h1
    obtain ⟨as, -, -, rfl⟩ := stepI_spec h1
    exact ih hF ⟨_, hle', call_rel hF hr0 hev0 hbd ht (prun_eff (s := CSt.init s.h) hrun1)⟩ (kill_dom hd) h2
  | argR hm hx hd =>
    intro rs bs a a' _ hr _ h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    obtain ⟨-, a2, as, -, hev, -⟩ := chk1_callR h1
    obtain ⟨l, hl⟩ := evalArgs_ex hev _ hm
    obtain ⟨a0, hle, hr0⟩ := hr
    exact valid_safe hr0 (chk_valid hle (held_valid hl)) hx hd
  | @callInR F s r f args bs is hbd ht _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    obtain ⟨-, a2, as, hs, -, -⟩ := chk1_callR h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, hok0, -⟩ := stepP_call_mono hle hs
    obtain ⟨a'', hc, -⟩ := checkFn_chk (hP f)
    exact ih (call_bridge hF hr0 hev0 hbd ht (.inl hok0)) (relJ_init cap _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc
  | @callR F s r f args bs is s1 ys hbd ht hrun1 hl _ ih =>
    intro rs bs' a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hrs, a2, as, hs, hev, rfl⟩ := chk1_callR h1
    obtain ⟨a0, hle, hr0⟩ := hr
    obtain ⟨as0, hev0, hok0, -⟩ := stepP_call_mono hle hs
    obtain ⟨ac, hc, hret⟩ := checkFn_chk (hP f)
    have hcF := call_bridge hF hr0 hev0 hbd ht (.inl hok0)
    have hcr := prun_sound hP hrun1 hcF (relJ_init cap _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc
    obtain ⟨as', -, -, rfl⟩ := stepP_call hs
    exact ih hF (callR_rel hF hle hr0 hs hev hbd ht (prun_eff (s := CSt.init s.h) hrun1) hcr hret hl)
      (retStep_dom (kill_dom hd) hrs) h2
  | brT _ ih | brE _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    obtain ⟨x, y, hx, hy, rfl⟩ := chk1_br h1
    first | exact ih hF hr hd hx | exact ih hF hr hd hy
  | brTNext hrun _ ih | brENext hrun _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨x, y, hx, hy, rfl⟩ := chk1_br h1
    first
    | exact ih hF ((prun_sound hP hrun hF hr hd hx).up (le_join_left _ _)) (join_dom (chk_dom hd hx) (chk_dom hd hy)) h2
    | exact ih hF ((prun_sound hP hrun hF hr hd hy).up (le_join_right _ _)) (join_dom (chk_dom hd hx) (chk_dom hd hy)) h2
  | loopIn _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, -⟩ := chk_cons h
    obtain ⟨hl, hdi, p, hp, -, -⟩ := loop_inv hd (chk1_loop h1)
    exact ih hF (hr.up hl) hdi hp
  | loopNext hrun _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hl, hdi, p, hp, hpl, hfix⟩ := loop_inv hd (chk1_loop h1)
    exact ih hF ((prun_sound hP hrun hF (hr.up hl) hdi hp).up hpl) hdi (by simp only [chk, hfix]; exact h2)
  | loopExit _ ih =>
    intro rs bs a a' hF hr hd h
    obtain ⟨a1, h1, h2⟩ := chk_cons h
    obtain ⟨hl, hdi, -⟩ := loop_inv hd (chk1_loop h1)
    exact ih hF (hr.up hl) hdi h2

/-- The borrow rules compose across calls, control flow and returned borrows. If every function passes the
checker, its result included, then no run of the program from any function, on any heap, along any path through
its branches and loops, uses a dangling borrow, in that function or in any function it calls at any depth. A
borrow a call returns points only into what the call's arguments point to, and does not outlive it. -/
theorem program_sound_ret {cap P} (hP : ∀ f, checkFn cap P (P f) = true) (f : Nat) (G : Heap) :
    ¬ PBad P Fr.entry (CSt.init G) (P f).body := fun hb => by
  obtain ⟨a', hc, -⟩ := checkFn_chk (hP f)
  exact prog_run_sound hP hb entry_ok (relJ_init _ _ (fun _ => rfl) (fun _ => rfl)) (dom_init _ _) hc

/-- The same for bodies that return no borrow (`checkP`). -/
theorem program_sound {cap P} (hP : ∀ f, checkP cap P (P f).body = true) (f : Nat) (G : Heap) :
    ¬ PBad P Fr.entry (CSt.init G) (P f).body :=
  program_sound_ret (fun g => checkFn_of_checkP (hP g)) f G

/-! ## A lambda passed straight to a library algorithm

`std::for_each(v.begin(), v.end(), [&out](int& e) { out.push_back(e); })`. The lambda runs only during the
call, so its by-reference captures are borrows for the call's duration only. The call is a call of a function
whose parameters are the range and one reference per capture, and whose body (the algorithm running the
lambda on elements of the range) may write through the range and through each capture its kind allows. The
range `[first, last)` is one argument holding the loans of both ends, so the iterator-range exemption is not
used. With that, the compiler's rule is the call-site rule with the captures as extra arguments (`alg_step`),
and `call_bridge` and `program_sound` cover it. -/

/-- A lambda's by-reference captures: each captured place and the kind of what the lambda does through it
(writes or only reads it; whether what is there may own memory). -/
structure Lam where
  caps : List (Ex × ElemKind)

def Lam.args (l : Lam) : List CArg := l.caps.map fun c => .ref c.1
def Lam.pars (l : Lam) : List Par := l.caps.map fun c => .ref c.2

/-- The rule at `alg(range, lam)`, stated on its own: the range and every capture are valid; each capture is
compared with the range under rule 5, and so is each pair of captures; the call is a write through the range
and through every capture that can write (rule 4), and it leaves no borrow behind. -/
def algStep (cap : Nat) (st : St) (kr : Par) (range : CArg) (l : Lam) : Option St :=
  match evalArg cap st range kr, evalArgs cap st l.args l.pars with
  | some R, some Cs => if Cs.all (compat R) && callOk Cs then some (kill st (callKill cap (R :: Cs))) else none
  | _, _ => none

/-- The reduction: the rule at an algorithm call is the checker's step at a call of the algorithm with the
captures as extra arguments. -/
theorem alg_step {cap P st f kr range} {l : Lam} (hf : (P f).params = kr :: l.pars) :
    stepP cap P st (.call f (range :: l.args)) = algStep cap st kr range l := by
  simp only [stepP, hf, evalArgs, algStep]
  cases evalArg cap st range kr <;> cases evalArgs cap st l.args l.pars <;> rfl

/-- So `call_bridge` covers the lambda: at an algorithm call the rule accepts, the callee's frame is right. -/
theorem alg_bridge {cap} {P : Prog} {a a' F s f kr range bs} {l : Lam} (hF : FrOk F) (hr : Rel cap a (vw F s))
    (hf : (P f).params = kr :: l.pars) (hs : algStep cap a kr range l = some a')
    (hb : Binds s (range :: l.args) (P f).params bs) (ht : Typed F (P f).params bs) :
    FrOk (callFr F (P f).params bs) := by
  rw [← alg_step hf] at hs
  obtain ⟨as, hev, hok, -⟩ := stepP_call hs
  exact call_bridge hF hr hev hb ht (.inl hok)

/-- The captures are borrows for the call only: after it the caller holds the loans it held before (rule 4
may have ended some), and none of the lambda's. -/
theorem alg_keeps_no_borrow {cap st st' kr range} {l : Lam} (hs : algStep cap st kr range l = some st') (r : Nat) :
    (st'.bor r).map (·.1) = (st.bor r).map (·.1) := by
  simp only [algStep] at hs; split at hs
  · split at hs
    · cases hs; simp [kill]
    · cases hs
  · cases hs

end SafeCxx
