-- Who frees a block (rules.md section 1, `_Owned_by(f)`): memory from an allocator is freed only by the
-- function that allocator names, wherever the block goes in between. Every place an owner is kept declares
-- one free function (plain `_Owned` means `free`), and every move into a place checks it. This model has
-- only that rule; double frees, leaks and use after free are Own.lean's and Core.lean's.
namespace SafeC.Family

/-- A free function: `free`, `sodium_free`, ... A block is known by the one its allocator names. -/
abbrev Fam := Nat

/-- What the checker knows of a local: null, freed by `f`, or from different allocators on different paths. -/
inductive K where
  | null
  | fam (f : Fam)
  | mixed
  deriving DecidableEq

/-- Locals `x`, `y` are not declared (the checker infers them); a field, global or out parameter `p`
declares its free function, and a function `g` that of its parameter and its result. -/
inductive Stmt where
  | skip
  /-- `x = alloc();`, where the allocator's memory is freed by `f`. -/
  | new (x : Nat) (f : Fam)
  /-- `f(x);` -/
  | free (x : Nat) (f : Fam)
  /-- `y = x;`, which moves. -/
  | move (y x : Nat)
  /-- `s->p = x;` -/
  | store (p x : Nat)
  /-- `x = _Take(s->p);` -/
  | take (x p : Nat)
  /-- `x = g(y);` -/
  | call (x g y : Nat)
  | seq (s t : Stmt)
  /-- `if (...) s else t`, with a condition the checker does not read. -/
  | ite (s t : Stmt)
  | loop (s : Stmt)

/-- A function: what frees its parameter (local 0) and its result (local 0 at the end). -/
structure Fn where
  param : Fam
  ret : Fam
  body : Stmt

structure Prog where
  place : Nat → Fam
  fn : Nat → Fn

/-- The checks, each of which can be turned off to show it is needed. -/
structure Rules where
  free : Bool := true
  store : Bool := true
  arg : Bool := true
  ret : Bool := true
  join : Bool := true

/-- Memory: the block each local and each place holds, as the function that must free it. -/
structure St where
  v : Nat → Option Fam
  p : Nat → Option Fam

def upd {α : Type} (g : Nat → α) (x : Nat) (a : α) : Nat → α := fun y => if y = x then a else g y

def entry (o : Option Fam) : Nat → Option Fam := upd (fun _ => none) 0 o

/-- Execution. `none` is UB: a block freed by a function that is not its allocator's. -/
inductive Run (P : Prog) : Stmt → St → Option St → Prop where
  | skip {s} : Run P .skip s (some s)
  | new {x f s} : Run P (.new x f) s (some ⟨upd s.v x (some f), s.p⟩)
  | freeNull {x f s} : s.v x = none → Run P (.free x f) s (some s)
  | free {x f s} : s.v x = some f → Run P (.free x f) s (some ⟨upd s.v x none, s.p⟩)
  | freeUB {x f g s} : s.v x = some g → g ≠ f → Run P (.free x f) s none
  | move {y x s} : Run P (.move y x) s (some ⟨upd (upd s.v x none) y (s.v x), s.p⟩)
  | store {p x s} : Run P (.store p x) s (some ⟨upd s.v x none, upd s.p p (s.v x)⟩)
  | take {x p s} : Run P (.take x p) s (some ⟨upd s.v x (s.p p), upd s.p p none⟩)
  | call {x g y s s'} : Run P (P.fn g).body ⟨entry (s.v y), s.p⟩ (some s') →
      Run P (.call x g y) s (some ⟨upd (upd s.v y none) x (s'.v 0), s'.p⟩)
  | callUB {x g y s} : Run P (P.fn g).body ⟨entry (s.v y), s.p⟩ none → Run P (.call x g y) s none
  | seq {a b s s' o} : Run P a s (some s') → Run P b s' o → Run P (.seq a b) s o
  | seqUB {a b s} : Run P a s none → Run P (.seq a b) s none
  | iteL {a b s o} : Run P a s o → Run P (.ite a b) s o
  | iteR {a b s o} : Run P b s o → Run P (.ite a b) s o
  | loopDone {a s} : Run P (.loop a) s (some s)
  | loopStep {a s s' o} : Run P a s (some s') → Run P (.loop a) s' o → Run P (.loop a) s o
  | loopUB {a s} : Run P a s none → Run P (.loop a) s none

/-- `k` may go where `f` frees. -/
def fits (k : K) (f : Fam) : Prop := k = .null ∨ k = .fam f

/-- `k'` says no more than `k`: what a join of paths may know. -/
def le (k k' : K) : Prop := k = .null ∨ k = k' ∨ k' = .mixed

def entryK (f : Fam) : Nat → K := upd (fun _ => .null) 0 (.fam f)

/-- The checker: `Ok G s G'`, from what is known before `s` to what is known after it. -/
inductive Ok (R : Rules) (P : Prog) : (Nat → K) → Stmt → (Nat → K) → Prop where
  | skip {G} : Ok R P G .skip G
  | new {G x f} : Ok R P G (.new x f) (upd G x (.fam f))
  | free {G x f} : (R.free = true → fits (G x) f) → Ok R P G (.free x f) (upd G x .null)
  | move {G y x} : Ok R P G (.move y x) (upd (upd G x .null) y (G x))
  | store {G p x} : (R.store = true → fits (G x) (P.place p)) → Ok R P G (.store p x) (upd G x .null)
  | take {G x p} : Ok R P G (.take x p) (upd G x (.fam (P.place p)))
  | call {G x g y} : (R.arg = true → fits (G y) (P.fn g).param) →
      Ok R P G (.call x g y) (upd (upd G y .null) x (.fam (P.fn g).ret))
  | seq {G G' G'' a b} : Ok R P G a G' → Ok R P G' b G'' → Ok R P G (.seq a b) G''
  | ite {G G1 G2 G' a b} : Ok R P G a G1 → Ok R P G b G2 →
      (R.join = true → ∀ x, le (G1 x) (G' x)) → (R.join = true → ∀ x, le (G2 x) (G' x)) →
      Ok R P G (.ite a b) G'
  /-- `H` is what holds at the top of every pass. -/
  | loop {G H H' a} : (∀ x, le (G x) (H x)) → Ok R P H a H' → (R.join = true → ∀ x, le (H' x) (H x)) →
      Ok R P G (.loop a) H

/-- Each function is checked alone, against what its own declaration says. -/
def FnOk (R : Rules) (P : Prog) (f : Fn) : Prop :=
  ∃ G, Ok R P (entryK f.param) f.body G ∧ (R.ret = true → fits (G 0) f.ret)

def ProgOk (R : Rules) (P : Prog) : Prop := ∀ g, FnOk R P (P.fn g)

/-- What is known of a local is true of the block in it. -/
def rep (k : K) : Option Fam → Prop
  | none => True
  | some f => k = .fam f ∨ k = .mixed

def Inv (P : Prog) (G : Nat → K) (s : St) : Prop :=
  (∀ x, rep (G x) (s.v x)) ∧ ∀ p, rep (.fam (P.place p)) (s.p p)

theorem rep_le {k k' o} (h : le k k') (r : rep k o) : rep k' o := by
  cases o with
  | none => trivial
  | some f =>
    rcases h with h | h | h
    · subst h; rcases r with r | r <;> cases r
    · subst h; exact r
    · exact Or.inr h

theorem rep_fits {k f o} (h : fits k f) (r : rep k o) : rep (.fam f) o := by
  cases o with
  | none => trivial
  | some g => rcases h with h | h <;> subst h <;> rcases r with r | r <;> first | cases r; done | exact Or.inl r

theorem rep_upd {G : Nat → K} {v : Nat → Option Fam} {x k o} (h : ∀ y, rep (G y) (v y)) (r : rep k o) :
    ∀ y, rep (upd G x k y) (upd v x o y) := by
  intro y; unfold upd; split
  · exact r
  · exact h y

theorem entry_rep {f o} (r : rep (.fam f) o) : ∀ x, rep (entryK f x) (entry o x) :=
  rep_upd (fun _ => trivial) r

/-- One run of a checked statement: never UB, and what the checker knows stays true. -/
theorem run_ok {P : Prog} (hP : ProgOk {} P) {s : Stmt} {m : St} {o : Option St} (r : Run P s m o) :
    ∀ {G G'}, Ok {} P G s G' → Inv P G m → ∃ m', o = some m' ∧ Inv P G' m' := by
  induction r with
  | skip => intro G G' h i; cases h; exact ⟨_, rfl, i⟩
  | new => intro G G' h i; cases h; exact ⟨_, rfl, rep_upd i.1 (Or.inl rfl), i.2⟩
  | @freeNull x f s hn =>
    intro G G' h i; cases h
    refine ⟨_, rfl, fun y => ?_, i.2⟩
    unfold upd; split
    · subst y; rw [hn]; trivial
    · exact i.1 y
  | free => intro G G' h i; cases h; exact ⟨_, rfl, rep_upd i.1 trivial, i.2⟩
  | @freeUB x f g s hg hne =>
    intro G G' h i; cases h with
    | free hf =>
      have r := rep_fits (hf rfl) (i.1 x)
      rw [hg] at r
      rcases r with r | r <;> cases r
      exact absurd rfl hne
  | @move y x s =>
    intro G G' h i; cases h
    exact ⟨_, rfl, rep_upd (rep_upd i.1 trivial) (i.1 x), i.2⟩
  | @store p x s =>
    intro G G' h i; cases h with
    | store hf =>
      refine ⟨_, rfl, rep_upd i.1 trivial, fun q => ?_⟩
      show rep _ (upd s.p p (s.v x) q)
      unfold upd; split
      · subst q; exact rep_fits (hf rfl) (i.1 x)
      · exact i.2 q
  | @take x p s =>
    intro G G' h i; cases h
    refine ⟨_, rfl, rep_upd i.1 (i.2 p), fun q => ?_⟩
    show rep _ (upd s.p p none q)
    unfold upd; split
    · trivial
    · exact i.2 q
  | @call x g y s s' _ ih =>
    intro G G' h i; cases h with
    | call ha =>
      obtain ⟨B, hb, hr⟩ := hP g
      obtain ⟨m', e, j⟩ := ih hb ⟨entry_rep (rep_fits (ha rfl) (i.1 y)), i.2⟩
      cases e
      exact ⟨_, rfl, rep_upd (rep_upd i.1 trivial) (rep_fits (hr rfl) (j.1 0)), j.2⟩
  | @callUB x g y s _ ih =>
    intro G G' h i; cases h with
    | call ha =>
      obtain ⟨B, hb, _⟩ := hP g
      obtain ⟨m', e, _⟩ := ih hb ⟨entry_rep (rep_fits (ha rfl) (i.1 y)), i.2⟩
      cases e
  | seq _ _ iha ihb =>
    intro G G' h i; cases h with
    | seq ha hb => obtain ⟨_, e, j⟩ := iha ha i; cases e; exact ihb hb j
  | seqUB _ iha =>
    intro G G' h i; cases h with
    | seq ha _ => obtain ⟨_, e, _⟩ := iha ha i; cases e
  | iteL _ ih =>
    intro G G' h i; cases h with
    | ite ha _ l _ => obtain ⟨m', e, j⟩ := ih ha i; exact ⟨m', e, fun x => rep_le (l rfl x) (j.1 x), j.2⟩
  | iteR _ ih =>
    intro G G' h i; cases h with
    | ite _ hb _ l => obtain ⟨m', e, j⟩ := ih hb i; exact ⟨m', e, fun x => rep_le (l rfl x) (j.1 x), j.2⟩
  | loopDone =>
    intro G G' h i; cases h with
    | loop l _ _ => exact ⟨_, rfl, fun x => rep_le (l x) (i.1 x), i.2⟩
  | loopStep _ _ iha ihl =>
    intro G G' h i; cases h with
    | loop l ha b =>
      obtain ⟨_, e, j⟩ := iha ha ⟨fun x => rep_le (l x) (i.1 x), i.2⟩
      cases e
      exact ihl (.loop (fun _ => Or.inr (Or.inl rfl)) ha b) ⟨fun x => rep_le (b rfl x) (j.1 x), j.2⟩
  | loopUB _ iha =>
    intro G G' h i; cases h with
    | loop l ha _ =>
      obtain ⟨_, e, _⟩ := iha ha ⟨fun x => rep_le (l x) (i.1 x), i.2⟩
      cases e

/-- A program whose functions all pass the checker frees every block with its own allocator's function. -/
theorem family_sound {P : Prog} (hP : ProgOk {} P) (g : Nat) {m : St} (a : Option Fam)
    (ha : rep (.fam (P.fn g).param) a) (hp : ∀ p, rep (.fam (P.place p)) (m.p p)) :
    ¬ Run P (P.fn g).body ⟨entry a, m.p⟩ none := by
  intro r
  obtain ⟨B, hb, _⟩ := hP g
  obtain ⟨_, e, _⟩ := run_ok hP r hb ⟨entry_rep ha, hp⟩
  cases e

/-! Each check is needed: without it a program passes and frees a block with the wrong function.
`free` is 0 and `sodium_free` is 1; function 0 is the program, function 1 one it calls. -/

/-- Accepted under `R`, and reaches UB from empty memory. -/
def Hole (R : Rules) (P : Prog) : Prop :=
  ProgOk R P ∧ Run P (P.fn 0).body ⟨entry none, fun _ => none⟩ none

def one (f : Fn) (h : Fn := ⟨0, 0, .skip⟩) : Prog := ⟨fun _ => 0, fun g => if g = 0 then f else h⟩

theorem one_ok {R f h} (a : FnOk R (one f h) f) (b : FnOk R (one f h) h) : ProgOk R (one f h) := by
  intro g; by_cases e : g = 0
  · subst e; exact a
  · simpa [one, e] using b

theorem skip_ok {R P} : FnOk R P ⟨0, 0, .skip⟩ := ⟨_, .skip, fun _ => Or.inr rfl⟩

/-- `x = malloc(8); sodium_free(x);` -/
theorem need_free : Hole { free := false } (one ⟨0, 0, .seq (.new 1 0) (.free 1 1)⟩) :=
  ⟨one_ok ⟨_, .seq .new (.free nofun), fun _ => Or.inr rfl⟩ skip_ok,
   .seq .new (.freeUB (g := 0) rfl (by decide))⟩

/-- `s->k = sodium_malloc(8); x = _Take(s->k); free(x);`, with `k` a plain `_Owned`. -/
theorem need_store : Hole { store := false }
    (one ⟨0, 0, .seq (.new 1 1) (.seq (.store 0 1) (.seq (.take 1 0) (.free 1 0)))⟩) :=
  ⟨one_ok ⟨_, .seq .new (.seq (.store nofun) (.seq .take (.free fun _ => Or.inr rfl))),
     fun _ => Or.inr rfl⟩ skip_ok,
   .seq .new (.seq .store (.seq .take (.freeUB (g := 1) rfl (by decide))))⟩

/-- `drop(sodium_malloc(8));`, where `drop(p)` is `free(p)`. -/
theorem need_arg : Hole { arg := false }
    (one ⟨0, 0, .seq (.new 1 1) (.call 2 1 1)⟩ ⟨0, 0, .free 0 0⟩) :=
  ⟨one_ok ⟨_, .seq .new (.call nofun), fun _ => Or.inr rfl⟩
     ⟨_, .free fun _ => Or.inr rfl, fun _ => Or.inl rfl⟩,
   .seq .new (.callUB (.freeUB (g := 1) rfl (by decide)))⟩

/-- `x = make(); free(x);`, where `make` returns `sodium_malloc(8)` as a plain `_Owned`. -/
theorem need_ret : Hole { ret := false }
    (one ⟨0, 0, .seq (.call 1 1 2) (.free 1 0)⟩ ⟨0, 0, .new 0 1⟩) :=
  ⟨one_ok ⟨_, .seq (.call fun _ => Or.inl rfl) (.free fun _ => Or.inr rfl), fun _ => Or.inr rfl⟩
     ⟨_, .new, nofun⟩,
   .seq (.call .new) (.freeUB (g := 1) rfl (by decide))⟩

/-- `if (c) x = malloc(8); else x = sodium_malloc(8); free(x);` -/
theorem need_join : Hole { join := false }
    (one ⟨0, 0, .seq (.ite (.new 1 0) (.new 1 1)) (.free 1 0)⟩) :=
  ⟨one_ok ⟨_, .seq (.ite (G' := upd (entryK 0) 1 (.fam 0)) .new .new nofun nofun)
     (.free fun _ => Or.inr rfl), fun _ => Or.inr rfl⟩ skip_ok,
   .seq (.iteR .new) (.freeUB (g := 1) rfl (by decide))⟩

/-- Not empty: a key kept in a field declared `_Owned_by(sodium_free)` passes. -/
theorem ok_field : FnOk {} ⟨fun _ => 1, fun _ => ⟨0, 0, .skip⟩⟩
    ⟨0, 0, .seq (.new 1 1) (.seq (.store 0 1) (.seq (.take 1 0) (.free 1 1)))⟩ :=
  ⟨_, .seq .new (.seq (.store fun _ => Or.inr rfl) (.seq .take (.free fun _ => Or.inr rfl))),
   fun _ => Or.inr rfl⟩

end SafeC.Family
