-- Safe C++: every place several borrows meet (a recipient: a call, a constructor, a container, a lambda) runs one
-- check, the overlap rule, and a program built from every recipient the compiler lists never uses a dangling borrow.
import SafeCxx.Compose
namespace SafeCxx

/-! ## One recipient judgement

A recipient receives several borrows at once and relies on them being apart: a function's frame (its
parameters, the object of a method included), or a value that holds several borrows (its elements). Each input is
an `Arg`: its loans, and whether the recipient may write through it. For a frame that is the parameter's kind (a
`T&` can write); for a value it is whether a write through the element may move memory (`ElemKind.moves`): a
value's elements are compared only where a write through one could free what another points into. -/

/-- The overlap check, the same at every recipient: no two inputs may overlap (rule 3) when one of them can write. -/
def recvOk (as : List Arg) : Bool := callOk as

/-- A recipient's inputs: one argument per borrow it receives, with the kind the recipient gives it. For a
constructor the library runs (`v.emplace_back(a, b)`) these are the constructor's parameter kinds, not those of
the library function that forwards to it. -/
structure Recv where
  args : List CArg
  pars : List Par

/-- The inputs' loans, if every input's borrows are valid and the recipient passes the overlap check. -/
def Recv.check (cap : Nat) (st : St) (r : Recv) : Option (List Arg) :=
  match evalArgs cap st r.args r.pars with
  | some as => if recvOk as then some as else none
  | none => none

def heldArg (r : Nat) : CArg := .ref ⟨.held r, []⟩

/-- A value's elements as a recipient: element `(r, k)` is borrow `r`, received with "can write" read as "a write
through it may move memory". -/
def valRecv (es : List (Nat × ElemKind)) : Recv :=
  ⟨es.map fun e => heldArg e.1, es.map fun e => .ref ⟨e.2.moves, e.2.owns⟩⟩

theorem evalArgs_val (cap : Nat) (st : St) : ∀ es : List (Nat × ElemKind),
    evalArgs cap st (valRecv es).args (valRecv es).pars =
      if es.all (fun e => (st.bor e.1).all (·.2)) then
        some (es.map fun e => (⟨e.2.moves, (st.bor e.1).map (·.1)⟩ : Arg)) else none
  | [] => rfl
  | e :: es => by
    have ih := evalArgs_val cap st es
    simp only [valRecv, List.map_cons, heldArg] at ih ⊢
    simp only [evalArgs, evalArg, evalA, ih, List.all_cons, applyOps]
    by_cases h1 : (st.bor e.1).all (·.2) = true <;> by_cases h2 : es.all (fun e => (st.bor e.1).all (·.2)) = true <;>
      simp [h1, h2]

/-- Building a value (`multi`: a braced list, an aggregate, a container of views, a store into one) is the
recipient check on its elements. -/
theorem multi_recv (cap : Nat) (fl : Loan → Loan → Bool) (st : St) (x : Nat) (es : List (Nat × ElemKind)) :
    (stepA cap fl multiOk st (.multi x es)).isSome = ((valRecv es).check cap st).isSome := by
  simp only [stepA, Recv.check, evalArgs_val, multiOk, recvOk, List.map_map, Function.comp_def]
  by_cases h : es.all (fun e => (st.bor e.1).all (·.2)) = true <;> simp only [h, Bool.true_and, Bool.false_and] <;>
    split <;> simp_all

/-- A call is the recipient whose kinds are the callee's parameters. -/
theorem call_recv (cap : Nat) (P : Prog) (st : St) (f : Nat) (args : List CArg) :
    (stepP cap P st (.call f args)).isSome = ((⟨args, (P f).params⟩ : Recv).check cap st).isSome := by
  simp only [stepP, Recv.check, recvOk]
  cases evalArgs cap st args (P f).params with
  | none => rfl
  | some as => by_cases hc : callOk as = true <;> simp [hc]

/-! ### Stores: checking each insertion is checking the finished value

The compiler checks a store into a value that already holds borrows (`t[i] = s`, `v.push_back(s)`, an argument
marked `[[clang::lifetime_capture_by(out)]]`) as the new borrow against everything the value holds, taken as one
input. That gives the value the overlap property element by element. -/

theorem compat_symm (a b : Arg) : compat a b = compat b a := by
  simp only [compat, Bool.and_comm]

theorem noOv_sub {A U B : Arg} (hs : ∀ l ∈ A.loans, l ∈ U.loans) (h : noOv U B = true) : noOv A B = true := by
  simp only [noOv, List.all_eq_true] at h ⊢
  exact fun l hl => h l (hs l hl)

theorem noOv_sub_right {A U B : Arg} (hs : ∀ l ∈ A.loans, l ∈ U.loans) (h : noOv B U = true) : noOv B A = true := by
  simp only [noOv, List.all_eq_true] at h ⊢
  exact fun l hl m hm => h l hl m (hs m hm)

/-- An input inside a bigger one (fewer loans, writes only if the bigger one does) is compatible with whatever
the bigger one is. -/
theorem compat_sub {A U n : Arg} (hs : ∀ l ∈ A.loans, l ∈ U.loans) (hm : A.mutable = true → U.mutable = true)
    (h : compat U n = true) : compat A n = true := by
  simp only [compat, Bool.and_eq_true, Bool.or_eq_true, Bool.not_eq_true'] at h ⊢
  obtain ⟨h1, h2⟩ := h
  refine ⟨?_, h2.imp id (noOv_sub_right hs)⟩
  cases hA : A.mutable
  · exact .inl rfl
  · exact .inr (noOv_sub hs (h1.resolve_left (by rw [hm hA]; simp)))

theorem callOk_snoc : ∀ {as : List Arg} {n : Arg}, callOk as = true → as.all (fun a => compat a n) = true →
    callOk (as ++ [n]) = true
  | [], _, _, _ => rfl
  | a :: as, n, h, hn => by
    simp only [callOk, Bool.and_eq_true, List.all_cons] at h hn
    simp only [List.cons_append, callOk, List.all_append, List.all_cons, List.all_nil, Bool.and_true,
      Bool.and_eq_true]
    exact ⟨⟨h.1, hn.1⟩, callOk_snoc h.2 hn.2⟩

/-- A store checked as the new input against the value's contents taken as one input: the value, element by
element, passes the overlap check. -/
theorem store_recv {old : List Arg} {n : Arg} (h : recvOk old = true)
    (hn : compat ⟨old.any (·.mutable), old.flatMap (·.loans)⟩ n = true) : recvOk (old ++ [n]) = true :=
  callOk_snoc h (List.all_eq_true.2 fun a ha =>
    compat_sub (fun _ hl => List.mem_flatMap.2 ⟨a, ha, hl⟩)
      (fun hm => List.any_eq_true.2 ⟨a, ha, hm⟩) hn)

/-- A store into `x` is the value `x` received again with its own contents and the new borrows; what it does to
`x` is the out-parameter step (`outFlow`). -/
theorem store_effect (st : St) (x : Nat) (k : ElemKind) (es : List (Nat × ElemKind)) :
    upd st.bor x (((x, k) :: es).flatMap fun e => st.bor e.1) =
      fun r => if [x].contains r then st.bor r ++ (es.map (·.1)).flatMap st.bor else st.bor r := by
  funext r
  by_cases h : r = x
  · subst h; simp [upd, List.flatMap_map]
  · simp [upd, h]

/-! ## Every recipient the compiler lists

`RIns` is a body instruction of a program at the level of the compiler's recipients. Each one elaborates to the
instructions of `Compose.lean`, so every recipient is a call (`call_recv`) or a value built (`multi_recv`), and
the checker at each is `Recv.check`. -/

inductive RIns
  /-- A straight-line instruction (`Ins`). -/
  | ins (i : Ins)
  /-- A call: a function, a method (the object is the first argument), an operator, a user-defined literal, a
  coroutine (its frame holds only parameters that cannot write; `Ins.suspend` is the `co_await`). -/
  | call (f : Nat) (args : List CArg)
  /-- `T x(a, b)`, `T(a, b)`: the constructor `f` runs on the borrows `rs`, and the new object `x` holds them. -/
  | ctor (x f : Nat) (rs : List Nat)
  /-- `obj.emplace_back(a, b)`, `std::optional<T>(std::in_place, a, b)`, `o.emplace(a, b)`: a library call whose
  recipient is the constructor `f`, run on the forwarded borrows `rs` with `f`'s parameter kinds. The library
  call changes `obj` (it may reallocate), and the value `x` (what `obj`'s elements hold) receives the borrows. -/
  | fwd (obj : Ex) (x : Nat) (kx : ElemKind) (f : Nat) (rs : List Nat)
  /-- `Two{a, b}`, `std::array<std::span<Node>, 2>{a, b}`, `std::vector<std::span<Node>>{a, b}`: a value built
  from the borrows `es` without a constructor of its own. -/
  | agg (x : Nat) (es : List (Nat × ElemKind))
  /-- `t[i] = s`, `v.push_back(s)`: the value `x` (of kind `kx`) receives the borrows `es`. -/
  | store (x : Nat) (kx : ElemKind) (es : List (Nat × ElemKind))
  /-- A lambda that runs only during the call (passed to an algorithm or a `[[clang::noescape]]` parameter, or
  called at once): its body `f` takes the captures `caps`, then the call's arguments `args`. A lambda that
  borrows and may outlive the call is refused, so it is no recipient. -/
  | lam (f : Nat) (caps args : List CArg)
  /-- The library calls the user's function `f` (a comparator, a predicate) on elements `e` of a range,
  possibly the same element for every parameter. -/
  | callback (f : Nat) (e : Ex)
  /-- `f(args)` where an argument is marked `[[clang::lifetime_capture_by(out)]]`: the call, then the value
  `x` that `out` refers to receives the borrows `es`. -/
  | captureBy (f : Nat) (args : List CArg) (x : Nat) (kx : ElemKind) (es : List (Nat × ElemKind))
  /-- `if` and loops (`PIns.br`, `PIns.loop`). The recipients inside a branch or a loop body are the calls and
  values built there, which the checker checks as it does anywhere else, from the joined state. -/
  | flow (p : PIns)
  deriving Repr

structure RFn where
  params : List Par
  body : List RIns

abbrev RProg := Nat → RFn

/-- The kind of a parameter as one input of a value: a value parameter can write or own if any element can. -/
def Par.kind : Par → ElemKind
  | .ref k => k
  | .many ks => ⟨ks.any (·.mutable), ks.any (·.owns)⟩

def ctorKinds (P : RProg) (f : Nat) (rs : List Nat) : List (Nat × ElemKind) :=
  rs.zip ((P f).params.map Par.kind)

def RIns.elab (P : RProg) : RIns → List PIns
  | .ins i => [.ins i]
  | .call f args => [.call f args]
  | .ctor x f rs => [.call f (rs.map heldArg), .ins (.multi x (ctorKinds P f rs))]
  | .fwd obj x kx f rs => [.call f (rs.map heldArg), .ins (.modify obj), .ins (.multi x ((x, kx) :: ctorKinds P f rs))]
  | .agg x es => [.ins (.multi x es)]
  | .store x kx es => [.ins (.multi x ((x, kx) :: es))]
  | .lam f caps args => [.call f (caps ++ args)]
  | .callback f e => [.call f ((P f).params.map fun _ => .ref e)]
  | .captureBy f args x kx es => [.call f args, .ins (.multi x ((x, kx) :: es))]
  | .flow p => [p]

def RProg.elab (P : RProg) : Prog := fun f => ⟨(P f).params, (P f).body.flatMap (RIns.elab P)⟩

/-- The checker on a body of recipients: rules 2 to 6 and, at every recipient, `Recv.check`. -/
def checkR (cap : Nat) (P : RProg) (body : List RIns) : Bool := checkP cap P.elab (body.flatMap (RIns.elab P))

/-- The recipient an instruction forms, in the state it is checked in. -/
def RIns.recv (P : RProg) : RIns → Option Recv
  | .ins (.multi _ es) => some (valRecv es)
  | .ins _ => none
  | .call f args => some ⟨args, (P f).params⟩
  | .ctor _ f rs | .fwd _ _ _ f rs => some ⟨rs.map heldArg, (P f).params⟩
  | .agg _ es => some (valRecv es)
  | .store x kx es => some (valRecv ((x, kx) :: es))
  | .lam f caps args => some ⟨caps ++ args, (P f).params⟩
  | .callback f e => some ⟨(P f).params.map fun _ => .ref e, (P f).params⟩
  | .captureBy f args _ _ _ => some ⟨args, (P f).params⟩
  | .flow _ => none

/-- Every recipient the checker accepts passes the overlap check on its inputs, with the recipient's kinds. -/
theorem recv_checked {cap : Nat} {P : RProg} {rs : List Nat} {bs : List Base} {st : St} {i : RIns} {rest : List PIns} {r : Recv}
    (hrun : runP cap P.elab rs bs st (i.elab P ++ rest) = true) (hr : i.recv P = some r) :
    (r.check cap st).isSome = true := by
  have hcall : ∀ f args is, runP cap P.elab rs bs st (.call f args :: is) = true →
      ((⟨args, (P.elab f).params⟩ : Recv).check cap st).isSome = true := fun f args is h => by
    obtain ⟨a', ha, -⟩ := runP_cons h
    rw [← call_recv, ← chk1_call cap P.elab rs bs, ha]; rfl
  have hmulti : ∀ x es is, runP cap P.elab rs bs st (.ins (.multi x es) :: is) = true →
      ((valRecv es).check cap st).isSome = true := fun x es is h => by
    obtain ⟨a', ha, -⟩ := runP_cons h
    rw [← multi_recv cap (flag cap), stepP_ins (chk1_ins ha).2]; rfl
  cases i with
  | ins j =>
    cases j <;> simp only [RIns.recv, reduceCtorEq, Option.some.injEq] at hr
    subst hr; exact hmulti _ _ _ hrun
  | call f args => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | ctor x f rs => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | fwd obj x kx f rs => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | agg x es => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hmulti _ _ _ hrun
  | store x kx es => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hmulti _ _ _ hrun
  | lam f caps args => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | callback f e => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | captureBy f args x kx es => simp only [RIns.recv, Option.some.injEq] at hr; subst hr; exact hcall _ _ _ hrun
  | flow p => simp [RIns.recv] at hr

/-- Soundness over every recipient. If every function body, written with the compiler's recipients (calls,
constructors direct or run by the library, aggregates, containers and stores of views, lambdas, library
callbacks, `lifetime_capture_by`), passes the checker, then no run of the program from any function, on any
heap, uses a borrow after its memory is freed or moved or its variable's scope ended, at any call depth. -/
theorem recipients_sound {cap : Nat} {P : RProg} (hP : ∀ f, checkR cap P (P f).body = true) (f : Nat) (G : Heap) :
    ¬ PBad P.elab Fr.entry (CSt.init G) (P.elab f).body :=
  program_sound hP f G

/-- A program of plain instructions and calls, as recipients. -/
def RProg.ofProg (P : Prog) : RProg := fun f =>
  ⟨(P f).params, (P f).body.map .flow⟩

theorem ofProg_elab (P : Prog) : (RProg.ofProg P).elab = P := by
  funext f
  have : ∀ l : List PIns, (l.map RIns.flow).flatMap
      (RIns.elab (RProg.ofProg P)) = l := by
    intro l; induction l with
    | nil => rfl
    | cons i l ih => simp [RIns.elab, ih]
  simp only [RProg.elab, RProg.ofProg, this]

/-- `recipients_sound` implies `program_sound`: a program of plain calls is a program of recipients. -/
theorem program_sound_of_recipients {cap : Nat} {P : Prog} (hP : ∀ f, checkP cap P (P f).body = true) (f : Nat)
    (G : Heap) : ¬ PBad P Fr.entry (CSt.init G) (P f).body := by
  have hR : ∀ g, checkR cap (RProg.ofProg P) (RProg.ofProg P g).body = true := fun g => by
    show checkP cap (RProg.ofProg P).elab ((RProg.ofProg P).elab g).body = true
    rw [ofProg_elab]; exact hP g
  have h := recipients_sound hR f G
  rwa [ofProg_elab] at h

end SafeCxx
