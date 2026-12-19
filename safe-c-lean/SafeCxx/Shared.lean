-- Safe C++ shared ownership (`std::shared_ptr`): copies of one pointer share one object, nothing may change the
-- object through any copy (SCX0085), and a borrow taken through a copy is a loan on that copy. Then no borrow
-- outlives the object: the object is freed only when its last copy lets go, and letting go ends the loans on
-- that copy. Without SCX0085 a change through one copy frees what a borrow through another points to.
import SafeCxx.Defs
namespace SafeCxx.Shared

/-- Events on the copies `a`, `b` (variables) of one `shared_ptr` and the borrows `r` taken through them.
`copy a b`: `b = a` (`b` lets go of what it held). `release a`: `a.reset()`, `a = nullptr`, `std::move(a)`,
or the end of `a`'s scope. `bor r a`: `const T& r = *a` (or a part of it). `write a`: a change of the object
through `a` (`a->push_back(1)`). -/
inductive Ev | copy (a b : Nat) | release (a : Nat) | bor (r a : Nat) | use (r : Nat) | write (a : Nat)
  deriving DecidableEq, Repr

/-! ## The checker

The model's rules on these events: a borrow through `a` is a loan on `a`; `copy a b` and `release a` change the
variable `b` or `a`, so rule 4 ends every loan on it (`a.*` and below); a change of the object through a copy is
refused (`ro`, SCX0085), or, with `ro = false`, ends the loans on that copy only. -/

structure St where
  bor : Nat → List (Nat × Bool)

def kill (st : St) (a : Nat) : St := ⟨fun r => (st.bor r).map fun x => (x.1, x.2 && x.1 != a)⟩

def step (ro : Bool) (st : St) : Ev → Option St
  | .copy _ b => some (kill st b)
  | .release a => some (kill st a)
  | .bor r a => some ⟨fun r' => if r' = r then [(a, true)] else st.bor r'⟩
  | .use r => if (st.bor r).all (·.2) then some st else none
  | .write a => if ro then none else some (kill st a)

def run (ro : Bool) : St → List Ev → Bool
  | _, [] => true
  | st, e :: es => match step ro st e with
    | some st' => run ro st' es
    | none => false

def check (ro : Bool) (es : List Ev) : Bool := run ro ⟨fun _ => []⟩ es

/-! ## Runs

One object. `owners` are the copies that point to it; it is freed when the last one lets go, and then no copy
points to it again (a copy is made only from a copy that points to it). `moved`: a change through a copy
reallocated its contents. A borrow `r` points into the object or elsewhere (`into r`). -/

structure CSt where
  owners : List Nat
  freed : Bool
  moved : Bool
  into : Nat → Bool

def letGo (s : CSt) (os : List Nat) : CSt := { s with owners := os, freed := s.freed || os.isEmpty }

inductive Step : CSt → Ev → CSt → Prop
  | copy {s a b} : Step s (.copy a b) (letGo s (s.owners.filter (· != b) ++ if s.owners.contains a then [b] else []))
  | release {s a} : Step s (.release a) (letGo s (s.owners.filter (· != a)))
  | bor {s r a} : Step s (.bor r a) { s with into := fun r' => if r' = r then s.owners.contains a else s.into r' }
  | use {s r} : Step s (.use r) s
  | write {s a} : Step s (.write a) { s with moved := s.moved || s.owners.contains a }

/-- A run reaches a use of a borrow into the object after it was freed or its contents moved. -/
inductive Bad : CSt → List Ev → Prop
  | use {s r es} : s.into r = true → (s.freed = true ∨ s.moved = true) → Bad s (.use r :: es)
  | step {s s' e es} : Step s e s' → Bad s' es → Bad s (e :: es)

def CSt.init (x : Nat) : CSt := ⟨[x], false, false, fun _ => false⟩

/-! ## Soundness -/

/-- A borrow into the object holds one loan, on the copy it was taken through, and while that loan is valid the
copy still points to the object; once freed, the object has no copy. With `ro`, its contents never moved. -/
structure Rel (ro : Bool) (a : St) (s : CSt) : Prop where
  bor : ∀ r, s.into r = true → ∃ c v, a.bor r = [(c, v)] ∧ (v = true → s.owners.contains c = true)
  freed : s.freed = true → s.owners = []
  moved : ro = true → s.moved = false

theorem contains_filter {l : List Nat} {c b : Nat} (h : l.contains c = true) (hne : (c != b) = true) :
    (l.filter (· != b)).contains c = true := by
  simp only [List.contains_iff_mem, List.mem_filter] at *; exact ⟨h, hne⟩

theorem step_pres {ro a a' s s' e} (hr : Rel ro a s) (ha : step ro a e = some a') (hs : Step s e s') : Rel ro a' s' := by
  cases hs with
  | @copy c b =>
    simp only [step, Option.some.injEq] at ha; subst ha
    refine ⟨fun r hi => ?_, fun hf => ?_, hr.moved⟩
    · obtain ⟨c', v, h1, h2⟩ := hr.bor r hi
      refine ⟨c', v && c' != b, by simp [kill, h1], fun hv => ?_⟩
      simp only [Bool.and_eq_true] at hv
      simp only [letGo, List.contains_append]
      rw [contains_filter (h2 hv.1) hv.2]; rfl
    · simp only [letGo, Bool.or_eq_true, List.isEmpty_iff] at hf ⊢
      rcases hf with hf | hf
      · have h0 := hr.freed hf; simp [h0]
      · exact hf
  | @release c =>
    simp only [step, Option.some.injEq] at ha; subst ha
    refine ⟨fun r hi => ?_, fun hf => ?_, hr.moved⟩
    · obtain ⟨c', v, h1, h2⟩ := hr.bor r hi
      refine ⟨c', v && c' != c, by simp [kill, h1], fun hv => ?_⟩
      simp only [Bool.and_eq_true] at hv
      exact contains_filter (h2 hv.1) hv.2
    · simp only [letGo, Bool.or_eq_true, List.isEmpty_iff] at hf ⊢
      rcases hf with hf | hf
      · have h0 := hr.freed hf; simp [h0]
      · exact hf
  | @bor r c =>
    simp only [step, Option.some.injEq] at ha; subst ha
    refine ⟨fun r' hi => ?_, hr.freed, hr.moved⟩
    by_cases h : r' = r
    · subst h; simp only [ite_true] at hi ⊢; exact ⟨c, true, rfl, fun _ => hi⟩
    · simp only [h, ite_false] at hi ⊢; exact hr.bor r' hi
  | use =>
    simp only [step] at ha; split at ha
    · cases ha; exact hr
    · cases ha
  | @write c =>
    simp only [step] at ha; split at ha
    · cases ha
    · rename_i hro; cases ha
      refine ⟨fun r hi => ?_, hr.freed, fun h => absurd h hro⟩
      obtain ⟨c', v, h1, h2⟩ := hr.bor r hi
      exact ⟨c', v && c' != c, by simp [kill, h1], fun hv => by simp only [Bool.and_eq_true] at hv; exact h2 hv.1⟩

theorem run_sound : ∀ {es a s}, Rel true a s → run true a es = true → ¬ Bad s es := by
  intro es; induction es with
  | nil => intro a s _ _ hb; cases hb
  | cons e es ih =>
    intro a s hr hrun hb
    simp only [run] at hrun; split at hrun
    · rename_i a' ha
      cases hb with
      | use hi hd =>
        simp only [step] at ha; split at ha
        · rename_i hv
          obtain ⟨c, v, h1, h2⟩ := hr.bor _ hi
          rw [h1] at hv; simp only [List.all_cons, List.all_nil, Bool.and_true] at hv
          have hc := h2 hv
          rcases hd with hd | hd
          · rw [hr.freed hd] at hc; cases hc
          · -- `moved` is set only by a write, and with `ro` there is none; without it, see `write_unsound`.
            rw [hr.moved rfl] at hd; cases hd
        · cases ha
      | step hs hb => exact ih (step_pres hr ha hs) hrun hb
    · cases hrun

/-- With SCX0085 (`ro`), no run of an accepted sequence of events uses a borrow into the shared object after the
object was freed or its contents moved, however many copies share it and in whatever order they let go. -/
theorem shared_sound {es : List Ev} (h : check true es = true) (x : Nat) : ¬ Bad (CSt.init x) es :=
  run_sound ⟨fun _ hi => by simp [CSt.init] at hi, fun h => by simp [CSt.init] at h, fun _ => rfl⟩ h

/-- Two read-only copies are never compared by rule 5, whatever their loans: a shared, read-only alias cannot
break exclusivity, since rule 5 only constrains arguments that can write. -/
theorem readonly_compat (l m : List Loan) : compat ⟨false, l⟩ ⟨false, m⟩ = true := rfl

/-! ## Without SCX0085

`auto b = a; const int& y = (*a)[0]; b->push_back(1); y;`: the change through `b` ends the loans on `b` only,
`y` holds a loan on `a`, and the run reads moved memory. -/

def writeOther : List Ev := [.copy 0 1, .bor 0 0, .write 1, .use 0]

theorem write_rejected : check true writeOther = false := by decide
theorem write_accepted_without_ro : check false writeOther = true := by decide

theorem write_unsound : Bad (CSt.init 0) writeOther :=
  .step .copy (.step .bor (.step .write (.use (by decide) (.inr (by decide)))))

/-- `auto b = a; const int& y = (*a)[0]; b.reset(); y;` is accepted and safe; `a.reset()` instead is rejected. -/
theorem release_other_ok : check true [.copy 0 1, .bor 0 0, .release 1, .use 0] = true := by decide
theorem release_same_rejected : check true [.copy 0 1, .bor 0 0, .release 0, .use 0] = false := by decide

end SafeCxx.Shared
