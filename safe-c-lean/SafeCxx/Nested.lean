-- Std values built from views (`pair<int, string_view>`, `vector<vector<string_view>>`): one set of loans for
-- the whole value covers every view inside it, at any depth, as long as a store through a part adds to the whole.
namespace SafeCxx.Nested

/-- A value: plain data, a view of owner `o`, or a std class holding other values (pair, vector, optional, map). -/
inductive Val | data | view (o : Nat) | node (parts : List Val)

/-- `Holds v o`: a view of owner `o` is somewhere inside `v`. -/
inductive Holds : Val → Nat → Prop
  | view (o) : Holds (.view o) o
  | node {ps p o} (hm : p ∈ ps) (h : Holds p o) : Holds (.node ps) o

/-- `Part v p`: `p` is `v` or a value inside it (`v[0]`, `p.second`, `v[0][1]`). -/
inductive Part : Val → Val → Prop
  | refl (v) : Part v v
  | node {ps q p} (hm : q ∈ ps) (h : Part q p) : Part (.node ps) p

/-- `Store v w v'`: `v'` is `v` after `w` was assigned to, or added to, some part of it. -/
inductive Store : Val → Val → Val → Prop
  | assign (v w) : Store v w w
  | add (ps w) : Store (.node ps) w (.node (w :: ps))
  | inside {l r p p' w} (h : Store p w p') : Store (.node (l ++ p :: r)) w (.node (l ++ p' :: r))

/-- Variables are numbered. `make x ys`: `x` is built from the values of `ys`. `part x y`: `x` is a copy of some part
of `y`. `store x y`: `y` goes into some part of `x`. `free o`: owner `o` dies or changes. `use x`: reads any view in `x`. -/
inductive Cmd | borrow (x o : Nat) | make (x : Nat) (ys : List Nat) | part (x y : Nat) | store (x y : Nat)
  | free (o : Nat) | use (x : Nat)

structure St where
  val : Nat → Val
  dead : Nat → Prop

def set {α} (f : Nat → α) (x : Nat) (a : α) : Nat → α := fun y => if y = x then a else f y

inductive Step : St → Cmd → St → Prop
  | borrow (s x o) : Step s (.borrow x o) { s with val := set s.val x (.view o) }
  | make (s x ys) : Step s (.make x ys) { s with val := set s.val x (.node (ys.map s.val)) }
  | part {s x y p} (h : Part (s.val y) p) : Step s (.part x y) { s with val := set s.val x p }
  | store {s x y v} (h : Store (s.val x) (s.val y) v) : Step s (.store x y) { s with val := set s.val x v }
  | free (s o) : Step s (.free o) { s with dead := fun q => q = o ∨ s.dead q }
  | use (s x) : Step s (.use x) s

/-- What the checker keeps: the loans of each variable (one set, whatever its shape) and the dead owners. -/
structure Chk where
  loans : Nat → List Nat
  dead : List Nat

/-- The checker. `none` is a refusal. `whole := false` is the broken variant: a store through a part is not recorded
on the variable. -/
def step (whole : Bool) (c : Chk) : Cmd → Option Chk
  | .borrow x o => if o ∈ c.dead then none else some { c with loans := set c.loans x [o] }
  | .make x ys => some { c with loans := set c.loans x (ys.flatMap c.loans) }
  | .part x y => some { c with loans := set c.loans x (c.loans y) }
  | .store x y => some (if whole then { c with loans := set c.loans x (c.loans y ++ c.loans x) } else c)
  | .free o => some { c with dead := o :: c.dead }
  | .use x => if (c.loans x).any (· ∈ c.dead) then none else some c

structure Agree (c : Chk) (s : St) : Prop where
  loans : ∀ x o, Holds (s.val x) o → o ∈ c.loans x
  dead : ∀ o, s.dead o → o ∈ c.dead

theorem part_holds {v p o} (h : Part v p) : Holds p o → Holds v o := by
  induction h with
  | refl => exact id
  | node hm _ ih => exact fun hp => .node hm (ih hp)

theorem store_holds {v w v' o} (h : Store v w v') : Holds v' o → Holds w o ∨ Holds v o := by
  induction h with
  | assign => exact .inl
  | add ps w =>
    intro h; cases h with
    | node hm hp =>
      rcases List.mem_cons.1 hm with rfl | hm
      · exact .inl hp
      · exact .inr (.node hm hp)
  | @inside l r p p' w _ ih =>
    intro h; cases h with
    | node hm hp =>
      rcases List.mem_append.1 hm with hl | hr
      · exact .inr (.node (List.mem_append.2 (.inl hl)) hp)
      · rcases List.mem_cons.1 hr with rfl | hr
        · rcases ih hp with hw | hv
          · exact .inl hw
          · exact .inr (.node (List.mem_append.2 (.inr (List.mem_cons.2 (.inl rfl)))) hv)
        · exact .inr (.node (List.mem_append.2 (.inr (List.mem_cons.2 (.inr hr)))) hp)

theorem step_agree {c c' s s' k} (ha : Agree c s) (hs : Step s k s') (hc : step true c k = some c') : Agree c' s' := by
  cases hs with
  | borrow x o =>
    simp only [step] at hc; split at hc
    · cases hc
    · cases hc; refine ⟨fun y q hq => ?_, ha.dead⟩
      by_cases h : y = x
      · simp only [set, h, ite_true] at hq ⊢; cases hq; simp
      · simp only [set, h, ite_false] at hq ⊢; exact ha.loans y q hq
  | make x ys =>
    simp only [step] at hc; cases hc; refine ⟨fun y q hq => ?_, ha.dead⟩
    by_cases h : y = x
    · simp only [set, h, ite_true] at hq ⊢
      cases hq with
      | node hm hp =>
        obtain ⟨z, hz, rfl⟩ := List.mem_map.1 hm
        exact List.mem_flatMap.2 ⟨z, hz, ha.loans z q hp⟩
    · simp only [set, h, ite_false] at hq ⊢; exact ha.loans y q hq
  | @part x y p hp =>
    simp only [step] at hc; cases hc; refine ⟨fun z q hq => ?_, ha.dead⟩
    by_cases h : z = x
    · simp only [set, h, ite_true] at hq ⊢; exact ha.loans y q (part_holds hp hq)
    · simp only [set, h, ite_false] at hq ⊢; exact ha.loans z q hq
  | @store x y v hv =>
    simp only [step, ite_true] at hc; cases hc; refine ⟨fun z q hq => ?_, ha.dead⟩
    by_cases h : z = x
    · simp only [set, h, ite_true] at hq ⊢
      rcases store_holds hv hq with hw | ho
      · exact List.mem_append.2 (.inl (ha.loans y q hw))
      · exact List.mem_append.2 (.inr (ha.loans x q ho))
    · simp only [set, h, ite_false] at hq ⊢; exact ha.loans z q hq
  | free o =>
    simp only [step] at hc; cases hc
    refine ⟨ha.loans, fun q hq => ?_⟩
    rcases hq with rfl | hq
    · simp
    · exact List.mem_cons.2 (.inr (ha.dead q hq))
  | use x =>
    simp only [step] at hc; split at hc
    · cases hc
    · cases hc; exact ha

/-- A run that reads a view of a dead owner. -/
inductive Bad : St → List Cmd → Prop
  | here {s x o ks} (h : Holds (s.val x) o) (hd : s.dead o) : Bad s (.use x :: ks)
  | next {s s' k ks} (h : Step s k s') (hb : Bad s' ks) : Bad s (k :: ks)

def check (whole : Bool) : Chk → List Cmd → Bool
  | _, [] => true
  | c, k :: ks => match step whole c k with
    | none => false
    | some c' => check whole c' ks

/-- An accepted program never reads a view of a dead owner, at any nesting depth. -/
theorem sound {ks} : ∀ {c s}, Agree c s → check true c ks = true → ¬ Bad s ks := by
  induction ks with
  | nil => intro c s _ _ hb; cases hb
  | cons k ks ih =>
    intro c s ha hc hb
    simp only [check] at hc
    split at hc
    · cases hc
    · rename_i c' hs
      cases hb with
      | here h hd =>
        simp only [step] at hs; split at hs
        · cases hs
        · rename_i hn
          exact hn (List.any_eq_true.2 ⟨_, ha.loans _ _ h, by simpa using ha.dead _ hd⟩)
      | next h hb => exact ih (step_agree ha h hs) hc hb

def c0 : Chk := ⟨fun _ => [], []⟩
def s0 : St := ⟨fun _ => .data, fun _ => False⟩
theorem agree0 : Agree c0 s0 := ⟨fun _ _ h => (nomatch h), fun _ h => h.elim⟩

/-- `sv = s; p = {1, sv}; t = p.second; use(t)`. -/
theorem pair_ok : check true c0 [.borrow 1 0, .make 2 [9, 1], .part 3 2, .use 3] = true := by decide
/-- The same with `s` gone before the read. -/
theorem pair_stale : check true c0 [.borrow 1 0, .make 2 [9, 1], .free 0, .part 3 2, .use 3] = false := by decide
/-- `v = {{}}; v[0].push_back(s); s dies; use(v)`. -/
def innerPush : List Cmd := [.make 1 [], .make 2 [1], .borrow 3 0, .store 2 3, .free 0, .use 2]
theorem inner_push_refused : check true c0 innerPush = false := by decide

/-- Without recording the store on the whole value the checker accepts `innerPush`, and it reads freed memory. -/
theorem inner_push_hole : check false c0 innerPush = true ∧ Bad s0 innerPush := by
  refine ⟨by decide, ?_⟩
  refine .next (.make _ 1 []) (.next (.make _ 2 [1]) (.next (.borrow _ 3 0) ?_))
  refine .next (.store (v := .node [.node [.view 0]]) ?_) (.next (.free _ 0) (.here (o := 0) ?_ (.inl rfl)))
  · exact Store.inside (l := []) (r := []) (.add [] (.view 0))
  · exact .node (List.mem_singleton.2 rfl) (.node (List.mem_singleton.2 rfl) (.view 0))

end SafeCxx.Nested
