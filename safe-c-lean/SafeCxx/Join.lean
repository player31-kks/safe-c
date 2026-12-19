-- Joins of loan states: the order the checker's dataflow works in, the join at the end of an `if` and at a
-- loop's head, and the fact that every step of the checker is monotone in it.
import SafeCxx.Sound
namespace SafeCxx

/-! ## The order

`Le a0 a`: `a` says at least as much as `a0`. Every loan `a0` holds for a borrow, `a` holds too, and if `a`
says it is valid, so does `a0`; every variable dead in `a0` is dead in `a`. So a borrow valid in `a` is valid
in `a0`, and `a` may hold more loans. A state the checker reached by joining paths is above the state of each
path; the soundness proof runs on the state of the path taken (`Rel`) and uses that it is below. -/

def LeL (l0 l : List (Loan × Bool)) : Prop := ∀ x ∈ l0, ∃ y ∈ l, y.1 = x.1 ∧ (y.2 = true → x.2 = true)

structure Le (a0 a : St) : Prop where
  bor : ∀ r, LeL (a0.bor r) (a.bor r)
  dead : ∀ b, a0.dead b = true → a.dead b = true

theorem LeL.refl (l : List (Loan × Bool)) : LeL l l := fun x hx => ⟨x, hx, rfl, id⟩

theorem LeL.trans {l1 l2 l3} (h1 : LeL l1 l2) (h2 : LeL l2 l3) : LeL l1 l3 := fun x hx => by
  obtain ⟨y, hy, e1, f1⟩ := h1 x hx
  obtain ⟨z, hz, e2, f2⟩ := h2 y hy
  exact ⟨z, hz, e2.trans e1, fun h => f1 (f2 h)⟩

theorem LeL.append {l1 l2 m1 m2} (h1 : LeL l1 m1) (h2 : LeL l2 m2) : LeL (l1 ++ l2) (m1 ++ m2) := fun x hx => by
  rcases List.mem_append.1 hx with hx | hx
  · obtain ⟨y, hy, h⟩ := h1 x hx; exact ⟨y, List.mem_append.2 (.inl hy), h⟩
  · obtain ⟨y, hy, h⟩ := h2 x hx; exact ⟨y, List.mem_append.2 (.inr hy), h⟩

theorem LeL.flatMap {α} {f g : α → List (Loan × Bool)} (h : ∀ e, LeL (f e) (g e)) (es : List α) :
    LeL (es.flatMap f) (es.flatMap g) := fun x hx => by
  obtain ⟨e, he, hx⟩ := List.mem_flatMap.1 hx
  obtain ⟨y, hy, h⟩ := h e x hx
  exact ⟨y, List.mem_flatMap.2 ⟨e, he, hy⟩, h⟩

theorem Le.refl (a : St) : Le a a := ⟨fun r => LeL.refl _, fun _ => id⟩

theorem Le.trans {a b c} (h1 : Le a b) (h2 : Le b c) : Le a c :=
  ⟨fun r => (h1.bor r).trans (h2.bor r), fun x h => h2.dead x (h1.dead x h)⟩

/-- A borrow valid in the upper state is valid in the lower one. -/
theorem LeL.valid {l0 l} (h : LeL l0 l) (hv : l.all (·.2) = true) : l0.all (·.2) = true :=
  List.all_eq_true.2 fun x hx => by
    obtain ⟨y, hy, -, hf⟩ := h x hx; exact hf (List.all_eq_true.1 hv y hy)

theorem LeL.loans {l0 l} (h : LeL l0 l) : ∀ L ∈ l0.map (·.1), L ∈ l.map (·.1) := fun L hL => by
  obtain ⟨x, hx, rfl⟩ := List.mem_map.1 hL
  obtain ⟨y, hy, e, -⟩ := h x hx
  exact List.mem_map.2 ⟨y, hy, e⟩

/-! ## The join

At the end of an `if`, a borrow may hold what either branch gave it, and a loan ended on either path is
ended: a borrow is valid only if every one of its loans is. A variable dead on either path is dead. -/

def joinL (l m : List (Loan × Bool)) : List (Loan × Bool) := l ++ m.filter fun x => !l.contains x

def join (a b : St) : St := ⟨fun r => joinL (a.bor r) (b.bor r), fun x => a.dead x || b.dead x⟩

theorem le_join_left (a b : St) : Le a (join a b) :=
  ⟨fun r x hx => ⟨x, List.mem_append.2 (.inl hx), rfl, id⟩, fun x h => by simp [join, h]⟩

theorem le_join_right (a b : St) : Le b (join a b) := by
  refine ⟨fun r x hx => ⟨x, ?_, rfl, id⟩, fun x h => by simp [join, h]⟩
  by_cases hc : (a.bor r).contains x
  · exact List.mem_append.2 (.inl (by simpa using hc))
  · exact List.mem_append.2 (.inr (List.mem_filter.2 ⟨hx, by simpa using hc⟩))

/-! ## Monotone steps -/

/-- An argument with fewer loans and the same kind. -/
def ArgLe (A0 A : Arg) : Prop := A0.mutable = A.mutable ∧ ∀ L ∈ A0.loans, L ∈ A.loans

theorem noOv_mono {A0 A B0 B : Arg} (ha : ArgLe A0 A) (hb : ArgLe B0 B) (h : noOv A B = true) : noOv A0 B0 = true := by
  simp only [noOv, List.all_eq_true] at h ⊢
  exact fun l hl m hm => h l (ha.2 l hl) m (hb.2 m hm)

theorem compat_mono {A0 A B0 B : Arg} (ha : ArgLe A0 A) (hb : ArgLe B0 B) (h : compat A B = true) :
    compat A0 B0 = true := by
  simp only [compat, Bool.and_eq_true, Bool.or_eq_true, Bool.not_eq_true'] at h ⊢
  rw [ha.1, hb.1]
  exact ⟨h.1.imp id (noOv_mono ha hb), h.2.imp id (noOv_mono hb ha)⟩

theorem All2.mem_left' {α β} {R : α → β → Prop} {l1 l2 x} (h : All2 R l1 l2) (hx : x ∈ l1) : ∃ y ∈ l2, R x y := by
  induction h with
  | nil => cases hx
  | cons hr _ ih =>
    rcases List.mem_cons.1 hx with rfl | hx
    · exact ⟨_, List.mem_cons_self .., hr⟩
    · obtain ⟨y, hy, h⟩ := ih hx; exact ⟨y, List.mem_cons_of_mem _ hy, h⟩

/-- Rule 5 is antitone: arguments with fewer loans pass where more do. -/
theorem callOk_mono : ∀ {as0 as : List Arg}, All2 ArgLe as0 as → callOk as = true → callOk as0 = true
  | _, _, .nil, _ => rfl
  | _, _, .cons (a := A0) (b := A) (as := as0) (bs := as) hA hs, h => by
    simp only [callOk, Bool.and_eq_true, List.all_eq_true] at h ⊢
    refine ⟨fun B0 hB0 => ?_, callOk_mono hs h.2⟩
    obtain ⟨B, hB, hBB⟩ := hs.mem_left' hB0
    exact compat_mono hA hBB (h.1 B hB)

theorem multiOk_mono {es0 es : List (ElemKind × List Loan)}
    (h : All2 (fun e0 e => e0.1 = e.1 ∧ ∀ L ∈ e0.2, L ∈ e.2) es0 es) (hm : multiOk es = true) : multiOk es0 = true :=
  callOk_mono (All2.map_both h fun ⟨h1, h2⟩ => ⟨by rw [h1], h2⟩) hm

theorem evalA_mono {cap a0 a e ls} (hle : Le a0 a) (h : evalA cap a e = some ls) :
    ∃ ls0, evalA cap a0 e = some ls0 ∧ ∀ L ∈ ls0, L ∈ ls := by
  match e, h with
  | ⟨.place b, os⟩, h => exact ⟨ls, h, fun _ => id⟩
  | ⟨.held r, os⟩, h =>
    simp only [evalA] at h ⊢; split at h
    · rename_i hv
      simp only [Option.some.injEq] at h; subst h
      refine ⟨_, by rw [if_pos ((hle.bor r).valid hv)], fun L hL => ?_⟩
      obtain ⟨x, hx, rfl⟩ := List.mem_map.1 hL
      obtain ⟨y, hy, e, -⟩ := hle.bor r x hx
      exact List.mem_map.2 ⟨y, hy, by rw [e]⟩
    · cases h

theorem kill_mono {a0 a : St} {p0 p : Loan → Bool} (hle : Le a0 a) (hp : ∀ Q, p0 Q = true → p Q = true) :
    Le (kill a0 p0) (kill a p) := by
  refine ⟨fun r x hx => ?_, hle.dead⟩
  simp only [kill, List.mem_map] at hx ⊢
  obtain ⟨x0, hx0, rfl⟩ := hx
  obtain ⟨y, hy, e, f⟩ := hle.bor r x0 hx0
  refine ⟨(y.1, y.2 && !p y.1), ⟨y, hy, rfl⟩, e, fun h => ?_⟩
  simp only [Bool.and_eq_true, Bool.not_eq_true'] at h ⊢
  refine ⟨f h.1, ?_⟩
  cases h0 : p0 x0.1
  · rfl
  · have := hp _ h0; rw [e] at h; rw [h.2] at this; cases this

theorem valid_all_mono {a0 a : St} (hle : Le a0 a) {es : List (Nat × ElemKind)}
    (h : es.all (fun e => (a.bor e.1).all (·.2)) = true) : es.all (fun e => (a0.bor e.1).all (·.2)) = true :=
  List.all_eq_true.2 fun e he => (hle.bor e.1).valid (List.all_eq_true.1 h e he)

/-- Every step of the checker is monotone: from a state below, the step succeeds and ends below. -/
theorem stepA_mono {cap a0 a a' i} (hle : Le a0 a) (h : stepA cap (flag cap) multiOk a i = some a') :
    ∃ a0', stepA cap (flag cap) multiOk a0 i = some a0' ∧ Le a0' a' := by
  cases i with
  | bor r e =>
    simp only [stepA, Option.map_eq_some_iff] at h
    obtain ⟨ls, hls, rfl⟩ := h
    obtain ⟨ls0, h0, hsub⟩ := evalA_mono hle hls
    refine ⟨{ a0 with bor := upd a0.bor r (ls0.map fun L => (L, !a0.dead L.base)) }, by simp only [stepA, h0, Option.map_some], ⟨fun r' => ?_, hle.dead⟩⟩
    simp only [upd]; split
    · intro x hx
      obtain ⟨L, hL, rfl⟩ := List.mem_map.1 hx
      refine ⟨(L, !a.dead L.base), List.mem_map.2 ⟨L, hsub L hL, rfl⟩, rfl, fun hd => ?_⟩
      simp only [Bool.not_eq_true'] at hd ⊢
      cases h0 : a0.dead L.base
      · rfl
      · rw [hle.dead _ h0] at hd; cases hd
    · exact hle.bor r'
  | modify e =>
    simp only [stepA, Option.map_eq_some_iff] at h
    obtain ⟨ls, hls, rfl⟩ := h
    obtain ⟨ls0, h0, hsub⟩ := evalA_mono hle hls
    refine ⟨_, by simp only [stepA, h0, Option.map_some]; exact rfl, kill_mono hle fun Q hQ => ?_⟩
    obtain ⟨P, hP, hf⟩ := List.any_eq_true.1 hQ
    exact List.any_eq_true.2 ⟨P, hsub P hP, hf⟩
  | endScope b =>
    simp only [stepA, Option.some.injEq] at h; subst h
    refine ⟨_, rfl, ⟨(kill_mono (p0 := (·.base == b)) (p := (·.base == b)) hle fun _ => id).bor, fun x hx => ?_⟩⟩
    simp only [updB] at hx ⊢; split
    · rfl
    · rename_i hne; simpa [hne] using hle.dead x (by simpa [hne] using hx)
  | enterScope b =>
    simp only [stepA, Option.some.injEq] at h; subst h
    refine ⟨_, rfl, ⟨hle.bor, fun x hx => ?_⟩⟩
    simp only [updB] at hx ⊢; split
    · rename_i he; simp [he] at hx
    · rename_i hne; simpa [hne] using hle.dead x (by simpa [hne] using hx)
  | use r =>
    simp only [stepA] at h; split at h
    · cases h; exact ⟨a0, by simp [stepA, (hle.bor r).valid ‹_›], hle⟩
    · cases h
  | multi r es =>
    simp only [stepA] at h; split at h
    · rename_i hc
      simp only [Bool.and_eq_true] at hc
      cases h
      have hmo : multiOk (es.map fun e => (e.2, (a0.bor e.1).map (·.1))) = true := by
        refine multiOk_mono ?_ hc.2
        have : ∀ l : List (Nat × ElemKind), All2 (fun (e0 e : ElemKind × List Loan) => e0.1 = e.1 ∧ ∀ L ∈ e0.2, L ∈ e.2)
            (l.map fun e => (e.2, (a0.bor e.1).map (·.1))) (l.map fun e => (e.2, (a.bor e.1).map (·.1))) := by
          intro l; induction l with
          | nil => exact .nil
          | cons e l ih => exact .cons ⟨rfl, (hle.bor e.1).loans⟩ ih
        exact this es
      refine ⟨{ a0 with bor := upd a0.bor r (es.flatMap fun e => a0.bor e.1) }, by simp only [stepA, valid_all_mono hle hc.1, hmo, Bool.and_self, ite_true], ⟨fun r' => ?_, hle.dead⟩⟩
      simp only [upd]; split
      · exact LeL.flatMap (fun e => hle.bor e.1) es
      · exact hle.bor r'
    · cases h
  | outFlow outs ins =>
    simp only [stepA, Option.some.injEq] at h; subst h
    refine ⟨_, rfl, ⟨fun r => ?_, hle.dead⟩⟩
    dsimp only; split
    · exact (hle.bor r).append (LeL.flatMap (fun j => hle.bor j) ins)
    · exact hle.bor r
  | suspend => simp only [stepA, Option.some.injEq] at h; subst h; exact ⟨a0, rfl, hle⟩

/-! ## Finite domains

A loop's state is a fixpoint, found by iterating; the checker tells it has one by comparing the state after the
body with the state before. `St` is a function of every borrow name and variable, so the comparison is made on
the names the function writes (`rs`) and the variables whose scope it ends (`bs`); every other borrow holds no
loan and every other variable is alive (`Dom`), so there the order holds. -/

def Dom (rs : List Nat) (bs : List Base) (a : St) : Prop :=
  (∀ r, r ∉ rs → a.bor r = []) ∧ (∀ b, b ∉ bs → a.dead b = false)

theorem dom_init (rs bs) : Dom rs bs St.init := ⟨fun _ _ => rfl, fun _ _ => rfl⟩

/-- The names an instruction writes are in the domain. -/
def insOk (rs : List Nat) (bs : List Base) : Ins → Bool
  | .bor r _ | .multi r _ => rs.contains r
  | .outFlow outs _ => outs.all rs.contains
  | .endScope b | .enterScope b => bs.contains b
  | _ => true

theorem kill_dom {rs bs a p} (h : Dom rs bs a) : Dom rs bs (kill a p) :=
  ⟨fun r hr => by simp [kill, h.1 r hr], h.2⟩

theorem join_dom {rs bs a b} (ha : Dom rs bs a) (hb : Dom rs bs b) : Dom rs bs (join a b) :=
  ⟨fun r hr => by simp [join, joinL, ha.1 r hr, hb.1 r hr], fun x hx => by simp [join, ha.2 x hx, hb.2 x hx]⟩

theorem stepA_dom {cap fl mo rs bs a a' i} (hd : Dom rs bs a) (hi : insOk rs bs i = true)
    (h : stepA cap fl mo a i = some a') : Dom rs bs a' := by
  cases i with
  | bor r e =>
    simp only [stepA, Option.map_eq_some_iff] at h
    obtain ⟨ls, -, rfl⟩ := h
    simp only [insOk, List.contains_iff_mem] at hi
    exact ⟨fun r' hr' => by simp only [upd]; rw [if_neg (by rintro rfl; exact hr' hi)]; exact hd.1 r' hr', hd.2⟩
  | modify e =>
    simp only [stepA, Option.map_eq_some_iff] at h
    obtain ⟨ls, -, rfl⟩ := h; exact kill_dom hd
  | endScope b =>
    simp only [stepA, Option.some.injEq] at h; subst h
    simp only [insOk, List.contains_iff_mem] at hi
    exact ⟨(kill_dom (p := (·.base == b)) hd).1, fun x hx => by simp only [updB]; rw [if_neg (by rintro rfl; exact hx hi)]; exact hd.2 x hx⟩
  | enterScope b =>
    simp only [stepA, Option.some.injEq] at h; subst h
    simp only [insOk, List.contains_iff_mem] at hi
    exact ⟨hd.1, fun x hx => by simp only [updB]; rw [if_neg (by rintro rfl; exact hx hi)]; exact hd.2 x hx⟩
  | use r => simp only [stepA] at h; split at h <;> cases h; exact hd
  | multi r es =>
    simp only [stepA] at h; split at h
    · cases h
      simp only [insOk, List.contains_iff_mem] at hi
      exact ⟨fun r' hr' => by simp only [upd]; rw [if_neg (by rintro rfl; exact hr' hi)]; exact hd.1 r' hr', hd.2⟩
    · cases h
  | outFlow outs ins =>
    simp only [stepA, Option.some.injEq] at h; subst h
    simp only [insOk, List.all_eq_true, List.contains_iff_mem] at hi
    refine ⟨fun r hr => ?_, hd.2⟩
    dsimp only; split
    · rename_i hc; exact absurd (hi r (by simpa using hc)) hr
    · exact hd.1 r hr
  | suspend => simp only [stepA, Option.some.injEq] at h; subst h; exact hd

/-- The order, decided on the domain. -/
def leOn (rs : List Nat) (bs : List Base) (a0 a : St) : Bool :=
  rs.all (fun r => (a0.bor r).all fun x => (a.bor r).any fun y => y.1 == x.1 && (!y.2 || x.2)) &&
    bs.all fun b => !a0.dead b || a.dead b

theorem leOn_le {rs bs a0 a} (hd : Dom rs bs a0) (h : leOn rs bs a0 a = true) : Le a0 a := by
  simp only [leOn, Bool.and_eq_true, List.all_eq_true, List.any_eq_true, Bool.or_eq_true,
    Bool.not_eq_true', beq_iff_eq] at h
  refine ⟨fun r x hx => ?_, fun b hb => ?_⟩
  · by_cases hr : r ∈ rs
    · obtain ⟨y, hy, e, f⟩ := h.1 r hr x hx
      exact ⟨y, hy, e, fun hy2 => by rcases f with f | f <;> simp_all⟩
    · rw [hd.1 r hr] at hx; cases hx
  · by_cases hbs : b ∈ bs
    · rcases h.2 b hbs with f | f <;> simp_all
    · rw [hd.2 b hbs] at hb; cases hb

/-! ## A loop's fixpoint

`iterFix n g a`: from `a`, join in what one more pass of the body (`g`) gives until a pass adds nothing, for at
most `n` rounds; the result is the state at the loop's head. Not converging in `n` rounds rejects the loop. -/

def iterFix (rs : List Nat) (bs : List Base) (g : St → Option St) : Nat → St → Option St
  | 0, _ => none
  | n + 1, a => match g a with
    | some p => if leOn rs bs p a then some a else iterFix rs bs g n (join a p)
    | none => none

/-- The state found is above the entry state, is in the domain, and is a fixpoint of the body. -/
theorem iterFix_spec {rs bs g} (hg : ∀ x y, Dom rs bs x → g x = some y → Dom rs bs y) :
    ∀ {n a inv}, Dom rs bs a → iterFix rs bs g n a = some inv →
      Le a inv ∧ Dom rs bs inv ∧ ∃ p, g inv = some p ∧ leOn rs bs p inv = true
  | 0, _, _, _, h => by cases h
  | n + 1, a, inv, hd, h => by
    simp only [iterFix] at h; split at h
    · rename_i p hp; split at h
      · cases h; exact ⟨Le.refl _, hd, p, hp, ‹_›⟩
      · obtain ⟨h1, h2, h3⟩ := iterFix_spec hg (join_dom hd (hg _ _ hd hp)) h
        exact ⟨(le_join_left _ _).trans h1, h2, h3⟩
    · cases h

/-- From the fixpoint, the search stops at once. -/
theorem iterFix_at {rs bs g n inv p} (hn : 0 < n) (hp : g inv = some p) (hl : leOn rs bs p inv = true) :
    iterFix rs bs g n inv = some inv := by
  cases n with
  | zero => cases hn
  | succ n => simp [iterFix, hp, hl]

end SafeCxx
