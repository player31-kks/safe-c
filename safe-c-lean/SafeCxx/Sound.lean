-- Safe C++ borrow rules: invalidation is complete (a), exclusivity gives disjoint memory (b), the depth
-- cap keeps both (c), and a checked program never uses a dangling borrow, out of scope or freed (d).
import SafeCxx.Defs
namespace SafeCxx

/-! ## Paths -/

theorem conc_hasStar {Q q k} (h : Conc Q q) (hk : CEl.elem k ∈ q) : hasStar Q = true := by
  induction h with
  | nil => cases hk
  | fld _ ih => exact ih (by simpa using hk)
  | star => rfl
  | any => rfl

theorem ov_nil_right : ∀ Q, ov Q [] = true
  | [] => rfl
  | .fld _ :: _ => rfl
  | .star :: _ => rfl
  | .any :: _ => rfl

theorem ov_star (p B) : ov (.star :: p) B = true := by cases B with | nil => rfl | cons x _ => cases x <;> rfl
theorem ov_any (p B) : ov (.any :: p) B = true := by cases B with | nil => rfl | cons x _ => cases x <;> rfl

theorem ov_comm : ∀ A B, ov A B = ov B A
  | [], [] => rfl
  | [], _ :: _ => by rw [ov_nil_right]; rfl
  | _ :: _, [] => by rw [ov_nil_right]; rfl
  | .star :: _, .star :: _ | .star :: _, .any :: _ | .any :: _, .star :: _ | .any :: _, .any :: _ => rfl
  | .star :: _, .fld _ :: _ | .fld _ :: _, .star :: _ => rfl
  | .any :: _, .fld _ :: _ | .fld _ :: _, .any :: _ => rfl
  | .fld f :: p, .fld g :: q => by
    by_cases h : f = g
    · subst h; simp [ov, ov_comm p q]
    · have h1 : (f == g) = false := by simp [h]
      have h2 : (g == f) = false := by simp [Ne.symm h]
      simp [ov, h1, h2]

/-- Dropping elements from the end of a path keeps "may overlap". -/
theorem ov_app_left : ∀ A X B, ov (A ++ X) B = true → ov A B = true
  | [], _, _, _ => rfl
  | _ :: _, _, [], _ => ov_nil_right _
  | .star :: _, _, _ :: _, _ => ov_star _ _
  | .any :: _, _, _ :: _, _ => ov_any _ _
  | .fld _ :: _, _, .star :: _, _ => rfl
  | .fld _ :: _, _, .any :: _, _ => rfl
  | .fld f :: A, X, .fld g :: B, h => by
    simp only [List.cons_append, ov, Bool.and_eq_true] at h ⊢; exact ⟨h.1, ov_app_left A X B h.2⟩

theorem ov_app_right (A B X) (h : ov A (B ++ X) = true) : ov A B = true := by
  rw [ov_comm] at h ⊢; exact ov_app_left B X A h

/-- The core of (a): memory under an element step below `p` is flagged by rule 4. -/
theorem under_flag {P p} (hp : Conc P p) : ∀ {Q q}, Conc Q q → UnderBuf p q → ov Q P = true ∧ hit Q P = true := by
  induction hp with
  | nil =>
    intro Q q hq ⟨m, k, n, he⟩
    have hs := conc_hasStar hq (k := k) (by simp [he])
    match Q, hs with
    | .fld _ :: _, hs => exact ⟨rfl, hs⟩
    | .star :: _, _ => exact ⟨rfl, rfl⟩
    | .any :: _, _ => exact ⟨rfl, rfl⟩
  | @fld P p f hp ih =>
    intro Q q hq ⟨m, k, n, he⟩
    cases hq with
    | nil => simp at he
    | @fld Q q g hq =>
      simp only [List.cons_append, List.cons.injEq, CEl.fld.injEq] at he
      obtain ⟨rfl, he⟩ := he
      have := ih hq ⟨m, k, n, he⟩
      simp [ov, hit, this.1, this.2]
    | star => simp at he
    | any => exact ⟨rfl, rfl⟩
  | @star P p j hp ih =>
    intro Q q hq ⟨m, k, n, he⟩
    cases hq with
    | nil => simp at he
    | fld => simp at he
    | @star Q q k' hq =>
      simp only [List.cons_append, List.cons.injEq, CEl.elem.injEq] at he
      obtain ⟨rfl, he⟩ := he
      have := ih hq ⟨m, k, n, he⟩
      exact ⟨rfl, this.2⟩
    | any => exact ⟨rfl, rfl⟩
  | @any P p d hp ih =>
    intro Q q hq ⟨m, k, n, he⟩
    have hs := conc_hasStar hq (k := k) (by simp [he])
    cases hq with
    | nil => simp at he
    | fld => exact ⟨rfl, hs⟩
    | star => exact ⟨rfl, rfl⟩
    | any => exact ⟨rfl, rfl⟩

/-- A `P` at the cap stands for `P ++ [**]`; checking against the shorter `P` flags at least as much. -/
theorem hit_app_any : ∀ Q P, hit Q (P ++ [.any]) = true → hit Q P = true
  | [], _, h => h
  | .fld _ :: _, [], h => by simpa [hit] using h
  | .star :: _, [], _ => rfl
  | .any :: _, [], _ => rfl
  | .fld f :: q, .fld g :: p, h => by
    by_cases e : f = g
    · subst e; simp only [List.cons_append, hit, ↓reduceIte] at h ⊢; exact hit_app_any q p h
    · simpa [hit, e] using h
  | .fld _ :: _, .star :: _, h | .fld _ :: _, .any :: _, h => by simpa [hit] using h
  | .star :: _, .fld _ :: _, _ | .star :: _, .any :: _, _ => rfl
  | .star :: q, .star :: p, h => by
    simp only [List.cons_append, hit] at h ⊢; exact hit_app_any q p h
  | .any :: _, .fld _ :: _, _ | .any :: _, .star :: _, _ | .any :: _, .any :: _, _ => rfl

/-- If one place is a prefix of the other, their paths may overlap. -/
theorem ov_of_prefix {A a} (ha : Conc A a) : ∀ {B b}, Conc B b → a <+: b → ov A B = true := by
  induction ha with
  | nil => intros; rfl
  | fld _ ih =>
    intro B b hb h
    cases hb with
    | nil => rfl
    | fld hb =>
      simp only [List.cons_prefix_cons, CEl.fld.injEq] at h
      obtain ⟨rfl, h⟩ := h
      simp [ov, ih hb h]
    | star => rfl
    | any => rfl
  | star => intros; exact ov_star _ _
  | any => intros; exact ov_any _ _

/-! ## The depth cap -/

theorem conc_app {A a B b} (ha : Conc A a) (hb : Conc B b) : Conc (A ++ B) (a ++ b) := by
  induction ha with
  | nil => exact hb
  | fld _ ih => exact .fld ih
  | star k _ ih => exact .star k ih
  | any d _ ih => rw [List.append_assoc]; exact .any d ih

theorem conc_one_any (d : List CEl) : Conc [.any] d := by simpa using Conc.any d .nil

/-- A path ending in `**` stands for anything deeper too. -/
theorem conc_any_ext (d : List CEl) : ∀ {A c}, Conc (A ++ [.any]) c → Conc (A ++ [.any]) (c ++ d) := by
  intro A
  induction A with
  | nil =>
    intro c h
    cases h with
    | any d0 h0 => cases h0; simpa using conc_one_any (d0 ++ d)
  | cons e A ih =>
    intro c h
    cases e with
    | fld f => cases h with | fld h => exact .fld (ih h)
    | star => cases h with | star k h => exact .star k (ih h)
    | any => cases h with | any d0 h => rw [List.append_assoc]; exact .any d0 (ih h)

theorem concC_elim {cap L c} (h : ConcC cap L c) : ∃ X, Conc (L ++ X) c ∧ (X = [] ∨ X = [.any]) := by
  rcases h with ⟨-, h⟩ | ⟨-, h⟩
  · exact ⟨[], by simpa using h, .inl rfl⟩
  · exact ⟨[.any], h, .inr rfl⟩

/-- (c) with (a): under the depth cap, rule 4 still flags every loan a modification may free. -/
theorem under_flag_cap {cap Q P q p} (hq : ConcC cap Q q) (hp : ConcC cap P p) (hu : UnderBuf p q) :
    ov Q P = true ∧ (hit Q P || decide (cap ≤ Q.length)) = true := by
  obtain ⟨X, hq', -⟩ := concC_elim hq
  obtain ⟨Y, hp', hY⟩ := concC_elim hp
  have hov := ov_app_right _ _ _ (ov_app_left _ _ _ (under_flag hp' hq' hu).1)
  refine ⟨hov, ?_⟩
  rcases hq with ⟨-, hq⟩ | ⟨hle, -⟩
  · have h := (under_flag hp' hq hu).2
    rcases hY with rfl | rfl
    · simp at h; simp [h]
    · simp [hit_app_any _ _ h]
  · simp [hle]

/-! ## (a) Invalidation is complete -/

/-- A write at `(b, p)` moves only what is under a buffer of `p`. -/
theorem write_moves {b p h h' b' q} (hw : Write b p h h') (hne : h'.addr b' q ≠ h.addr b' q) :
    b' = b ∧ UnderBuf p q := by
  have hb : b' = b := Classical.byContradiction fun hn => hne (hw.frame b' q fun h => hn h.1).1
  subst hb
  exact ⟨rfl, Classical.byContradiction fun hn => hne (hw.inline q hn)⟩

/-- (a): if a modification at a place of `P` may free the place a loan `Q` points to, rule 4 flags `Q`. -/
theorem invalidation_complete {b Q P q p h h'} (hq : Conc Q q) (hp : Conc P p) (hw : Write b p h h')
    (hne : h'.addr b q ≠ h.addr b q) : ov Q P = true ∧ hit Q P = true :=
  under_flag hp hq (write_moves hw hne).2

/-- (a) and (c) for the checker's `flag`, loans with bases. -/
theorem flag_complete {cap Q P q p h h' b} (hq : ConcC cap Q.els q) (hp : ConcC cap P.els p)
    (hP : P.base = b) (hw : Write b p h h') (hne : h'.addr Q.base q ≠ h.addr Q.base q) : flag cap Q P = true := by
  obtain ⟨hb, hu⟩ := write_moves hw hne
  have := under_flag_cap hq hp hu
  simp only [flag, mayOv, Bool.and_eq_true, beq_iff_eq]
  exact ⟨⟨hb.trans hP.symm, this.1⟩, this.2⟩

/-! ## (b) Exclusivity gives disjointness -/

theorem prefix_ov {cap A a B b} (ha : ConcC cap A a) (hb : ConcC cap B b) (h : a <+: b ∨ b <+: a) :
    ov A B = true := by
  obtain ⟨X, ha', -⟩ := concC_elim ha
  obtain ⟨Y, hb', -⟩ := concC_elim hb
  apply ov_app_right _ _ Y; apply ov_app_left _ X
  rcases h with h | h
  · exact ov_of_prefix ha' hb' h
  · rw [ov_comm]; exact ov_of_prefix hb' ha' h

/-- (b): if two loans do not may-overlap, a write anywhere at or inside a place of the first leaves
everything at or inside a place of the second as it was: addresses and contents. -/
theorem excl_frame {cap l m p q h h'} (hov : mayOv l m = false) (hp : ConcC cap l.els p) (hq : ConcC cap m.els q)
    (hw : Write l.base p h h') : ∀ r, q <+: r → h'.addr m.base r = h.addr m.base r ∧ h'.val m.base r = h.val m.base r := by
  intro r hr
  apply hw.frame
  rintro ⟨hb, hpr⟩
  have := prefix_ov hp hq (List.prefix_or_prefix_of_prefix hpr hr)
  simp [mayOv, hb, this] at hov

/-- What rule 5 promises for an ordered pair of arguments: a write through the first, if it can mutate,
does not touch what the second points to. -/
def Excl (cap : Nat) (a b : Arg) : Prop :=
  a.mutable = true → ∀ l ∈ a.loans, ∀ m ∈ b.loans, ∀ p q h h', ConcC cap l.els p → ConcC cap m.els q →
    Write l.base p h h' → ∀ r, q <+: r → h'.addr m.base r = h.addr m.base r ∧ h'.val m.base r = h.val m.base r

theorem excl_of {cap a b} (hc : (!a.mutable || noOv a b) = true) : Excl cap a b := by
  intro hm l hl m hm' p q h h' hp hq hw
  simp only [hm, Bool.not_true, Bool.false_or, noOv, List.all_eq_true, Bool.not_eq_eq_eq_not,
    Bool.not_true] at hc
  exact excl_frame (hc l hl m hm') hp hq hw

/-- (b) for rule 5: an accepted call's arguments are pairwise exclusive. -/
theorem callOk_sound {cap} : ∀ {as : List Arg}, callOk as = true → as.Pairwise fun a b => Excl cap a b ∧ Excl cap b a
  | [], _ => .nil
  | a :: as, h => by
    simp only [callOk, Bool.and_eq_true, List.all_eq_true] at h
    refine List.pairwise_cons.2 ⟨fun b hb => ?_, callOk_sound h.2⟩
    have := h.1 b hb
    simp only [compat, Bool.and_eq_true] at this
    exact ⟨excl_of this.1, excl_of this.2⟩

/-- Rule 5 with iterator ranges: every pair of arguments of an accepted call is exclusive (both
directions), unless both are iterators of one range. -/
theorem callOkR_sound {cap} : ∀ {as : List RArg}, callOkR as = true →
    as.Pairwise fun a b => sameRange a b = true ∨ (Excl cap a.1 b.1 ∧ Excl cap b.1 a.1)
  | [], _ => .nil
  | a :: as, h => by
    simp only [callOkR, Bool.and_eq_true, List.all_eq_true] at h
    refine List.pairwise_cons.2 ⟨fun b hb => ?_, callOkR_sound h.2⟩
    have := h.1 b hb
    simp only [compatR, Bool.or_eq_true] at this
    rcases this with hs | hc
    · exact .inl hs
    · simp only [compat, Bool.and_eq_true] at hc
      exact .inr ⟨excl_of hc.1, excl_of hc.2⟩

/-- The other half: inside the callee, an iterator parameter holds the loans of every argument of its
range, so the invalidation rule sees a change through any of them. -/
theorem calleeLoans_range {as : List RArg} {a b : RArg} (hb : b ∈ as) (hs : sameRange a b = true) :
    ∀ l ∈ b.1.loans, l ∈ calleeLoans as a := by
  intro l hl
  have ha : a.2.isSome = true := by simp only [sameRange, Bool.and_eq_true] at hs; exact hs.1
  simp only [calleeLoans, ha, ite_true, List.mem_flatMap, List.mem_filter]
  exact ⟨b, ⟨hb, hs⟩, hl⟩

/-! ## Creating borrows (rule 2) -/

theorem ext_sound {cap L c x e} (hx : Conc [e] x) (h : ConcC cap L.els c) : ConcC cap (ext cap L e).els (c ++ x) := by
  unfold ext; split
  · rename_i hlt
    rcases h with ⟨-, h⟩ | ⟨hle, -⟩
    · have h1 := conc_app h hx
      by_cases hl : (L.els ++ [e]).length < cap
      · exact .inl ⟨hl, h1⟩
      · refine .inr ⟨by simp at hl ⊢; omega, ?_⟩
        simpa using conc_app h1 (conc_one_any [])
    · omega
  · rename_i hle
    rcases h with ⟨hlt, -⟩ | ⟨-, h⟩
    · omega
    · exact .inr ⟨by omega, conc_any_ext x h⟩

/-- Changing which element the last step goes to stays inside the same path: `*` and `**` allow any. -/
theorem conc_sibling {A c} (h : Conc A c) : ∀ {c0 k} (k' : Nat), c = c0 ++ [.elem k] → Conc A (c0 ++ [.elem k']) := by
  induction h with
  | nil => intro c0 k k' he; simp at he
  | @fld p c f h ih =>
    intro c0 k k' he
    cases c0 with
    | nil => simp at he
    | cons x c0 =>
      simp only [List.cons_append, List.cons.injEq] at he
      obtain ⟨rfl, he⟩ := he
      exact .fld (ih k' he)
  | @star p c j h ih =>
    intro c0 k k' he
    cases c0 with
    | nil =>
      simp only [List.nil_append, List.cons.injEq] at he
      obtain ⟨-, rfl⟩ := he
      exact .star k' h
    | cons x c0 =>
      simp only [List.cons_append, List.cons.injEq] at he
      obtain ⟨rfl, he⟩ := he
      exact .star j (ih k' he)
  | @any p c d h ih =>
    intro c0 k k' he
    rcases List.eq_nil_or_concat c with rfl | ⟨L, b, rfl⟩
    · simp only [List.append_nil] at he; subst he
      simpa using Conc.any (c0 ++ [.elem k']) h
    · simp only [List.concat_eq_append] at h ih he ⊢; rw [← List.append_assoc] at he
      obtain ⟨h1, h2⟩ := List.append_inj' he rfl
      simp only [List.cons.injEq, and_true] at h2; subst h2; subst h1
      rw [List.append_assoc]; exact .any d (ih k' rfl)

theorem concC_sibling {cap A c0 k} (k' : Nat) (h : ConcC cap A (c0 ++ [.elem k])) : ConcC cap A (c0 ++ [.elem k']) := by
  rcases h with ⟨hl, h⟩ | ⟨hl, h⟩
  · exact .inl ⟨hl, conc_sibling h k' rfl⟩
  · exact .inr ⟨hl, conc_sibling h k' rfl⟩

theorem apply_base (cap o L) : (Op.apply cap o L).base = L.base := by
  cases o <;> simp only [Op.apply, ext] <;> (try split) <;> rfl

theorem ops_sound {cap os c c'} (h : OpsC os c c') :
    ∀ {L : Loan}, ConcC cap L.els c → ConcC cap (applyOps cap os L).els c' ∧ (applyOps cap os L).base = L.base := by
  induction h with
  | nil => intro L hL; exact ⟨hL, rfl⟩
  | fld _ ih =>
    intro L hL
    have := ih (L := Op.apply cap (.fld _) L) (ext_sound (.fld .nil) hL)
    exact ⟨this.1, this.2.trans (apply_base ..)⟩
  | own k _ ih =>
    intro L hL
    have := ih (L := Op.apply cap .own L) (ext_sound (.star k .nil) hL)
    exact ⟨this.1, this.2.trans (apply_base ..)⟩
  | call d _ ih =>
    intro L hL
    have := ih (L := Op.apply cap .call L) (ext_sound (conc_one_any d) hL)
    exact ⟨this.1, this.2.trans (apply_base ..)⟩
  | thru k' _ ih =>
    intro L hL
    exact ih (L := L) (concC_sibling k' hL)

/-! ## Lists of loans -/

theorem All2.map_both {α β γ δ} {R : α → β → Prop} {S : γ → δ → Prop} {f : α → γ} {g : β → δ} {l1 l2}
    (h : All2 R l1 l2) (H : ∀ {x y}, R x y → S (f x) (g y)) : All2 S (l1.map f) (l2.map g) := by
  induction h with
  | nil => exact .nil
  | cons r _ ih => exact .cons (H r) ih

theorem All2.map_left {α β γ} {R : α → β → Prop} {S : γ → β → Prop} {f : α → γ} {l1 l2}
    (h : All2 R l1 l2) (H : ∀ {x y}, R x y → S (f x) y) : All2 S (l1.map f) l2 := by
  simpa using All2.map_both (g := id) h H

theorem All2.trans {α β γ} {R : α → β → Prop} {S : β → γ → Prop} {T : α → γ → Prop} {l1 l2 l3}
    (h1 : All2 R l1 l2) (h2 : All2 S l2 l3) (H : ∀ {x y z}, R x y → S y z → T x z) : All2 T l1 l3 := by
  induction h1 generalizing l3 with
  | nil => cases h2; exact .nil
  | cons r _ ih => cases h2 with | cons s h2 => exact .cons (H r s) (ih h2)

theorem All2.mem_right {α β} {R : α → β → Prop} {l1 l2 y} (h : All2 R l1 l2) (hy : y ∈ l2) : ∃ x ∈ l1, R x y := by
  induction h with
  | nil => cases hy
  | cons r _ ih =>
    rcases List.mem_cons.1 hy with rfl | hy
    · exact ⟨_, List.mem_cons_self .., r⟩
    · obtain ⟨x, hx, rx⟩ := ih hy; exact ⟨x, List.mem_cons_of_mem _ hx, rx⟩

/-! ## (d) Scope, and the whole checker -/

/-- A held loan and a place it may point to: the place is in the loan, and while the loan is valid the
variable is in scope and the memory there has not moved. -/
def LoanRel (cap : Nat) (s : CSt) (x : Loan × Bool) (y : Base × List CEl × Nat) : Prop :=
  y.1 = x.1.base ∧ ConcC cap x.1.els y.2.1 ∧ (x.2 = true → s.alive y.1 = true ∧ s.h.addr y.1 y.2.1 = y.2.2)

structure Rel (cap : Nat) (a : St) (s : CSt) : Prop where
  alive : ∀ b, s.alive b = !a.dead b
  bor : ∀ r, All2 (LoanRel cap s) (a.bor r) (s.bor r)

theorem concC_root (cap) : ConcC cap ([] : List El) [] := by
  by_cases h : 0 < cap
  · exact .inl ⟨h, .nil⟩
  · exact .inr ⟨by simp; omega, conc_one_any []⟩

theorem evalA_sound {cap a s e ls cs} (hr : Rel cap a s) (he : evalA cap a e = some ls) (hc : EvC s e cs) :
    All2 (fun L (c : Base × List CEl) => c.1 = L.base ∧ ConcC cap L.els c.2) ls cs := by
  cases hc with
  | @place b os c hops =>
    simp only [evalA, Option.some.injEq] at he; subst he
    have := ops_sound hops (L := ⟨b, []⟩) (concC_root cap)
    exact .cons ⟨this.2.symm, this.1⟩ .nil
  | @held r os cs hall =>
    simp only [evalA] at he; split at he
    · simp only [Option.some.injEq] at he; subst he
      refine All2.map_left (All2.trans (hr.bor r) hall fun hxy hyz => ?_) id
      have := ops_sound hyz.2 hxy.2.1
      exact ⟨hyz.1.symm.trans (hxy.1.trans this.2.symm), this.1⟩
    · cases he

theorem valid_safe {cap a s r x} (hr : Rel cap a s) (hv : (a.bor r).all (·.2) = true) (hx : x ∈ s.bor r) :
    ¬ Dangles s x := by
  obtain ⟨y, hy, -, -, h⟩ := (hr.bor r).mem_right hx
  have := h (List.all_eq_true.1 hv y hy)
  rintro (h' | h') <;> simp_all

theorem step_pres {cap a a' s s' i} (hr : Rel cap a s) (ha : stepA cap (flag cap) a i = some a')
    (hs : StepC s i s') : Rel cap a' s' := by
  cases hs with
  | bor hev =>
    simp only [stepA, Option.map_eq_some_iff] at ha
    obtain ⟨ls, hls, rfl⟩ := ha
    have hall := evalA_sound hr hls hev
    refine ⟨hr.alive, fun r' => ?_⟩
    simp only [upd]; split
    · exact All2.map_both hall fun ⟨h1, h2⟩ => ⟨h1, h2, fun hv => ⟨by
        rw [hr.alive, h1]; simpa using hv, rfl⟩⟩
    · exact hr.bor r'
  | modify hev hmem hw =>
    simp only [stepA, Option.map_eq_some_iff] at ha
    obtain ⟨ls, hls, rfl⟩ := ha
    have hall := evalA_sound hr hls hev
    obtain ⟨P, hP, hPb, hPc⟩ := hall.mem_right hmem
    refine ⟨hr.alive, fun r' => All2.map_left (hr.bor r') fun {x y} ⟨h1, h2, h3⟩ => ⟨h1, h2, fun hv => ?_⟩⟩
    simp only [Bool.and_eq_true, Bool.not_eq_eq_eq_not, Bool.not_true, List.any_eq_false] at hv
    obtain ⟨ha, hd⟩ := h3 hv.1
    refine ⟨ha, Classical.byContradiction fun hne => ?_⟩
    apply hv.2 P hP; apply flag_complete h2 hPc hPb.symm hw
    rw [← h1, hd]; exact hne
  | endScope =>
    simp only [stepA, Option.some.injEq] at ha; subst ha
    refine ⟨fun x => ?_, fun r => All2.map_left (hr.bor r) fun {x y} ⟨h1, h2, h3⟩ => ⟨h1, h2, fun hv => ?_⟩⟩
    · simp only [updB]; split <;> simp [hr.alive]
    · simp only [Bool.and_eq_true, Bool.not_eq_eq_eq_not, Bool.not_true, beq_eq_false_iff_ne] at hv
      have := h3 hv.1
      simp only [updB]; rw [ite_eq_right_iff.mpr (by intro h; exact absurd (h1.symm.trans h) hv.2)]; exact this
  | use =>
    simp only [stepA] at ha; split at ha
    · cases ha; exact hr
    · cases ha

theorem run_cons {cap fl a i is} (h : runA cap fl a (i :: is) = true) :
    ∃ a', stepA cap fl a i = some a' ∧ runA cap fl a' is = true := by
  simp only [runA] at h; split at h
  · exact ⟨_, ‹_›, h⟩
  · cases h

theorem step_eval {cap fl a a' i e} (ha : stepA cap fl a i = some a') (hi : i.ex? = some e) :
    ∃ ls, evalA cap a e = some ls := by
  cases i <;> simp only [Ins.ex?, Option.some.injEq, reduceCtorEq] at hi <;> subst hi <;>
    simp only [stepA, Option.map_eq_some_iff] at ha <;> obtain ⟨ls, h, -⟩ := ha <;> exact ⟨ls, h⟩

theorem run_sound {cap} : ∀ {is a s}, Rel cap a s → runA cap (flag cap) a is = true → ¬ Bad s is := by
  intro is
  induction is with
  | nil => intro a s _ _ hb; cases hb
  | cons i is ih =>
    intro a s hr hrun hb
    obtain ⟨a', ha, hrun'⟩ := run_cons hrun
    cases hb with
    | use hx hd =>
      simp only [stepA] at ha; split at ha
      · exact valid_safe hr ‹_› hx hd
      · cases ha
    | deref hi hx hd =>
      obtain ⟨ls, hls⟩ := step_eval ha hi
      simp only [evalA] at hls; split at hls
      · exact valid_safe hr ‹_› hx hd
      · cases hls
    | step hs hb => exact ih (step_pres hr ha hs) hrun' hb

/-- (d) and the whole checker: no run of an accepted program uses a borrow whose variable's scope ended or
whose memory a modification freed. -/
theorem check_sound {cap is} (h : check cap is = true) (heap : Heap) : ¬ Bad (CSt.init heap) is :=
  run_sound ⟨fun _ => rfl, fun _ => .nil⟩ h

/-- (d) directly: ending a scope invalidates every loan on that variable. -/
theorem endScope_kills {cap fl a a' b} (ha : stepA cap fl a (.endScope b) = some a') :
    ∀ r x, x ∈ a'.bor r → x.1.base = b → x.2 = false := by
  simp only [stepA, Option.some.injEq] at ha; subst ha
  intro r x hx hb
  simp only [kill, List.mem_map] at hx
  obtain ⟨y, -, rfl⟩ := hx
  simp_all

/-- A borrow made of a variable whose scope already ended is invalid from the start. -/
theorem bor_dead {cap fl a a' r e} (ha : stepA cap fl a (.bor r e) = some a') :
    ∀ x, x ∈ a'.bor r → a.dead x.1.base = true → x.2 = false := by
  simp only [stepA, Option.map_eq_some_iff] at ha
  obtain ⟨ls, -, rfl⟩ := ha
  intro x hx hd
  simp only [upd, ↓reduceIte, List.mem_map] at hx
  obtain ⟨L, -, rfl⟩ := hx
  simp_all

end SafeCxx
