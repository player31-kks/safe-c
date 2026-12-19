-- Safe C++ borrow rules: invalidation is complete (a), exclusivity gives disjoint memory (b), the depth
-- cap keeps both (c), a checked program never uses a dangling borrow, out of scope or freed (d), and with the
-- overlap rule neither does a function given a value holding several borrows (e).
import SafeCxx.Defs
namespace SafeCxx

/-! ## Paths -/

theorem conc_hasStar {Q q k} (h : Conc Q q) (hk : CEl.elem k ∈ q) : hasStar Q = true := by
  induction h with
  | nil => cases hk
  | fld _ ih => exact ih (by simpa using hk)
  | star => rfl
  | any => rfl
  | idx => rfl

theorem ov_nil_right : ∀ Q, ov Q [] = true
  | [] => rfl
  | .fld _ :: _ => rfl
  | .star :: _ => rfl
  | .any :: _ => rfl
  | .idx _ :: _ => rfl

theorem ov_star (p B) : ov (.star :: p) B = true := by cases B with | nil => rfl | cons x _ => cases x <;> rfl
theorem ov_any (p B) : ov (.any :: p) B = true := by cases B with | nil => rfl | cons x _ => cases x <;> rfl

theorem ov_comm : ∀ A B, ov A B = ov B A
  | [], [] => rfl
  | [], _ :: _ => by rw [ov_nil_right]; rfl
  | _ :: _, [] => by rw [ov_nil_right]; rfl
  | .star :: _, .star :: _ | .star :: _, .any :: _ | .any :: _, .star :: _ | .any :: _, .any :: _ => rfl
  | .star :: _, .fld _ :: _ | .fld _ :: _, .star :: _ => rfl
  | .any :: _, .fld _ :: _ | .fld _ :: _, .any :: _ => rfl
  | .idx _ :: _, .fld _ :: _ | .fld _ :: _, .idx _ :: _ => rfl
  | .idx _ :: _, .star :: _ | .star :: _, .idx _ :: _ => rfl
  | .idx _ :: _, .any :: _ | .any :: _, .idx _ :: _ => rfl
  | .fld f :: p, .fld g :: q => by
    by_cases h : f = g
    · subst h; simp [ov, ov_comm p q]
    · have h1 : (f == g) = false := by simp [h]
      have h2 : (g == f) = false := by simp [Ne.symm h]
      simp [ov, h1, h2]
  | .idx f :: p, .idx g :: q => by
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
  | .fld _ :: _, _, .idx _ :: _, _ => rfl
  | .idx _ :: _, _, .fld _ :: _, _ => rfl
  | .idx _ :: _, _, .star :: _, _ => rfl
  | .idx _ :: _, _, .any :: _, _ => rfl
  | .fld f :: A, X, .fld g :: B, h => by
    simp only [List.cons_append, ov, Bool.and_eq_true] at h ⊢; exact ⟨h.1, ov_app_left A X B h.2⟩
  | .idx f :: A, X, .idx g :: B, h => by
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
    | .idx _ :: _, _ => exact ⟨rfl, rfl⟩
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
    | idx => simp at he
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
    | @idx Q q k' hq =>
      simp only [List.cons_append, List.cons.injEq, CEl.elem.injEq] at he
      obtain ⟨rfl, he⟩ := he
      have := ih hq ⟨m, k, n, he⟩
      exact ⟨rfl, this.2⟩
  | @any P p d hp ih =>
    intro Q q hq ⟨m, k, n, he⟩
    have hs := conc_hasStar hq (k := k) (by simp [he])
    cases hq with
    | nil => simp at he
    | fld => exact ⟨rfl, hs⟩
    | star => exact ⟨rfl, rfl⟩
    | any => exact ⟨rfl, rfl⟩
    | idx => exact ⟨rfl, rfl⟩
  | @idx P p j hp ih =>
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
    | @idx Q q k' hq =>
      simp only [List.cons_append, List.cons.injEq, CEl.elem.injEq] at he
      obtain ⟨rfl, he⟩ := he
      have := ih hq ⟨m, k, n, he⟩
      simp [ov, hit, this.1, this.2]

/-- A `P` at the cap stands for `P ++ [**]`; checking against the shorter `P` flags at least as much. -/
theorem hit_app_any : ∀ Q P, hit Q (P ++ [.any]) = true → hit Q P = true
  | [], _, h => h
  | .fld _ :: _, [], h => by simpa [hit] using h
  | .star :: _, [], _ => rfl
  | .any :: _, [], _ => rfl
  | .idx _ :: _, [], _ => rfl
  | .fld f :: q, .fld g :: p, h => by
    by_cases e : f = g
    · subst e; simp only [List.cons_append, hit, ↓reduceIte] at h ⊢; exact hit_app_any q p h
    · simpa [hit, e] using h
  | .fld _ :: _, .star :: _, h | .fld _ :: _, .any :: _, h | .fld _ :: _, .idx _ :: _, h => by simpa [hit] using h
  | .star :: _, .fld _ :: _, _ | .star :: _, .any :: _, _ => rfl
  | .star :: q, .star :: p, h | .star :: q, .idx _ :: p, h | .idx _ :: q, .star :: p, h => by
    simp only [List.cons_append, hit] at h ⊢; exact hit_app_any q p h
  | .idx _ :: _, .fld _ :: _, _ | .idx _ :: _, .any :: _, _ => rfl
  | .idx f :: q, .idx g :: p, h => by
    by_cases e : f = g
    · subst e; simp only [List.cons_append, hit, ↓reduceIte] at h ⊢; exact hit_app_any q p h
    · simp [hit, e]
  | .any :: _, .fld _ :: _, _ | .any :: _, .star :: _, _ | .any :: _, .any :: _, _ | .any :: _, .idx _ :: _, _ => rfl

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
    | idx => rfl
  | star => intros; exact ov_star _ _
  | any => intros; exact ov_any _ _
  | idx _ _ ih =>
    intro B b hb h
    cases hb with
    | nil => rfl
    | fld => rfl
    | idx _ hb =>
      simp only [List.cons_prefix_cons, CEl.elem.injEq] at h
      obtain ⟨rfl, h⟩ := h
      simp [ov, ih hb h]
    | star => rfl
    | any => rfl

/-! ## The depth cap -/

theorem conc_app {A a B b} (ha : Conc A a) (hb : Conc B b) : Conc (A ++ B) (a ++ b) := by
  induction ha with
  | nil => exact hb
  | fld _ ih => exact .fld ih
  | star k _ ih => exact .star k ih
  | any d _ ih => rw [List.append_assoc]; exact .any d ih
  | idx k _ ih => exact .idx k ih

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
    | idx k => cases h with | idx _ h => exact .idx k (ih h)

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

theorem conc_erase {A c} (h : Conc A c) : Conc (eraseIdx A) c := by
  induction h with
  | nil => exact .nil
  | fld _ ih => exact .fld ih
  | star k _ ih => exact .star k ih
  | any d _ ih => exact .any d ih
  | idx k _ ih => exact .star k ih

theorem eraseIdx_append : ∀ A B, eraseIdx (A ++ B) = eraseIdx A ++ eraseIdx B
  | [], _ => rfl
  | .fld _ :: A, B | .star :: A, B | .any :: A, B | .idx _ :: A, B => by
    simp only [List.cons_append, eraseIdx, eraseIdx_append A B]

theorem eraseIdx_length : ∀ A, (eraseIdx A).length = A.length
  | [] => rfl
  | .fld _ :: A | .star :: A | .any :: A | .idx _ :: A => by simp [eraseIdx, eraseIdx_length A]

/-- Changing which element the last step goes to stays inside the same path once pass indices are
forgotten: `*` and `**` allow any element, `idx k` only element `k`. -/
theorem conc_sibling {A c} (h : Conc A c) : ∀ {c0 k} (k' : Nat), c = c0 ++ [.elem k] → Conc (eraseIdx A) (c0 ++ [.elem k']) := by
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
      exact .star k' (conc_erase h)
    | cons x c0 =>
      simp only [List.cons_append, List.cons.injEq] at he
      obtain ⟨rfl, he⟩ := he
      exact .star j (ih k' he)
  | @idx p c j h ih =>
    intro c0 k k' he
    cases c0 with
    | nil =>
      simp only [List.nil_append, List.cons.injEq] at he
      obtain ⟨-, rfl⟩ := he
      exact .star k' (conc_erase h)
    | cons x c0 =>
      simp only [List.cons_append, List.cons.injEq] at he
      obtain ⟨rfl, he⟩ := he
      exact .star j (ih k' he)
  | @any p c d h ih =>
    intro c0 k k' he
    rcases List.eq_nil_or_concat c with rfl | ⟨L, b, rfl⟩
    · simp only [List.append_nil] at he; subst he
      have := Conc.any (c0 ++ [.elem k']) (conc_erase h); rw [List.append_nil] at this; exact this
    · simp only [List.concat_eq_append] at h ih he ⊢; rw [← List.append_assoc] at he
      obtain ⟨h1, h2⟩ := List.append_inj' he rfl
      simp only [List.cons.injEq, and_true] at h2; subst h2; subst h1
      rw [List.append_assoc]; exact .any d (ih k' rfl)

theorem concC_sibling {cap A c0 k} (k' : Nat) (h : ConcC cap A (c0 ++ [.elem k])) :
    ConcC cap (eraseIdx A) (c0 ++ [.elem k']) := by
  rcases h with ⟨hl, h⟩ | ⟨hl, h⟩
  · exact .inl ⟨by rw [eraseIdx_length]; exact hl, conc_sibling h k' rfl⟩
  · refine .inr ⟨by rw [eraseIdx_length]; exact hl, ?_⟩
    have := conc_sibling h k' rfl
    rwa [eraseIdx_append] at this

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
    exact ih (L := { L with els := eraseIdx L.els }) (concC_sibling k' hL)
  | pass k _ ih =>
    intro L hL
    have := ih (L := Op.apply cap (.pass k) L) (ext_sound (.idx k .nil) hL)
    exact ⟨this.1, this.2.trans (apply_base ..)⟩

/-! ## Lists of loans -/

theorem All2.map_both {α β γ δ} {R : α → β → Prop} {S : γ → δ → Prop} {f : α → γ} {g : β → δ} {l1 l2}
    (h : All2 R l1 l2) (H : ∀ {x y}, R x y → S (f x) (g y)) : All2 S (l1.map f) (l2.map g) := by
  induction h with
  | nil => exact .nil
  | cons r _ ih => exact .cons (H r) ih

theorem All2.map_left {α β γ} {R : α → β → Prop} {S : γ → β → Prop} {f : α → γ} {l1 l2}
    (h : All2 R l1 l2) (H : ∀ {x y}, R x y → S (f x) y) : All2 S (l1.map f) l2 := by
  simpa using All2.map_both (g := id) h H

theorem All2.imp {α β} {R S : α → β → Prop} (H : ∀ {x y}, R x y → S x y) : ∀ {l1 l2}, All2 R l1 l2 → All2 S l1 l2
  | _, _, .nil => .nil
  | _, _, .cons h t => .cons (H h) (All2.imp H t)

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

theorem All2.append {α β} {R : α → β → Prop} {l1 l2 l3 l4} (h1 : All2 R l1 l2) (h2 : All2 R l3 l4) :
    All2 R (l1 ++ l3) (l2 ++ l4) := by
  induction h1 with
  | nil => exact h2
  | cons r _ ih => exact .cons r ih

theorem All2.flatMap {α β γ} {R : β → γ → Prop} {f : α → List β} {g : α → List γ} :
    ∀ {l : List α}, (∀ x ∈ l, All2 R (f x) (g x)) → All2 R (l.flatMap f) (l.flatMap g)
  | [], _ => .nil
  | x :: l, H => by
    simp only [List.flatMap_cons]
    exact (H x (List.mem_cons_self ..)).append (All2.flatMap fun y hy => H y (List.mem_cons_of_mem _ hy))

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

theorem step_pres {cap mo a a' s s' i} (hr : Rel cap a s) (ha : stepA cap (flag cap) mo a i = some a')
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
  | enterScope =>
    simp only [stepA, Option.some.injEq] at ha; subst ha
    refine ⟨fun x => ?_, fun r => (hr.bor r).imp fun {x y} ⟨h1, h2, h3⟩ => ⟨h1, h2, fun hv => ?_⟩⟩
    · simp only [updB]; split <;> simp [hr.alive]
    · obtain ⟨ha, hd⟩ := h3 hv; refine ⟨?_, hd⟩; simp only [updB]; split <;> simp [ha]
  | use =>
    simp only [stepA] at ha; split at ha
    · cases ha; exact hr
    · cases ha
  | multi =>
    simp only [stepA] at ha; split at ha
    · cases ha
      refine ⟨hr.alive, fun r' => ?_⟩
      simp only [upd]; split
      · exact All2.flatMap fun e _ => hr.bor e.1
      · exact hr.bor r'
    · cases ha
  | outFlow =>
    simp only [stepA, Option.some.injEq] at ha; subst ha
    refine ⟨hr.alive, fun r' => ?_⟩
    dsimp only; split
    · exact All2.append (hr.bor r') (All2.flatMap fun j _ => hr.bor j)
    · exact hr.bor r'
  | suspend hn =>
    -- Nothing moved: every loan still points where it did.
    simp only [stepA, Option.some.injEq] at ha; subst ha
    exact ⟨hr.alive, fun r => (hr.bor r).imp fun ⟨h1, h2, h3⟩ =>
      ⟨h1, h2, fun hv => ⟨(h3 hv).1, (hn _ _).trans (h3 hv).2⟩⟩⟩

theorem run_cons {cap fl mo a i is} (h : runA cap fl mo a (i :: is) = true) :
    ∃ a', stepA cap fl mo a i = some a' ∧ runA cap fl mo a' is = true := by
  simp only [runA] at h; split at h
  · exact ⟨_, ‹_›, h⟩
  · cases h

theorem step_eval {cap fl mo a a' i e} (ha : stepA cap fl mo a i = some a') (hi : i.ex? = some e) :
    ∃ ls, evalA cap a e = some ls := by
  cases i <;> simp only [Ins.ex?, Option.some.injEq, reduceCtorEq] at hi <;> subst hi <;>
    simp only [stepA, Option.map_eq_some_iff] at ha <;> obtain ⟨ls, h, -⟩ := ha <;> exact ⟨ls, h⟩

theorem run_sound {cap mo} : ∀ {is a s}, Rel cap a s → runA cap (flag cap) mo a is = true → ¬ Bad s is := by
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
theorem checkFlow_sound {cap is} (h : checkFlow cap is = true) (heap : Heap) : ¬ Bad (CSt.init heap) is :=
  run_sound ⟨fun _ => rfl, fun _ => .nil⟩ h

theorem check_sound {cap is} (h : check cap is = true) (heap : Heap) : ¬ Bad (CSt.init heap) is :=
  run_sound ⟨fun _ => rfl, fun _ => .nil⟩ h

/-- (d) directly: ending a scope invalidates every loan on that variable. -/
theorem endScope_kills {cap fl mo a a' b} (ha : stepA cap fl mo a (.endScope b) = some a') :
    ∀ r x, x ∈ a'.bor r → x.1.base = b → x.2 = false := by
  simp only [stepA, Option.some.injEq] at ha; subst ha
  intro r x hx hb
  simp only [kill, List.mem_map] at hx
  obtain ⟨y, -, rfl⟩ := hx
  simp_all

/-- A borrow made of a variable whose scope already ended is invalid from the start. -/
theorem bor_dead {cap fl mo a a' r e} (ha : stepA cap fl mo a (.bor r e) = some a') :
    ∀ x, x ∈ a'.bor r → a.dead x.1.base = true → x.2 = false := by
  simp only [stepA, Option.map_eq_some_iff] at ha
  obtain ⟨ls, -, rfl⟩ := ha
  intro x hx hd
  simp only [upd, ↓reduceIte, List.mem_map] at hx
  obtain ⟨L, -, rfl⟩ := hx
  simp_all

/-! ## (e) A function given a value holding several borrows -/

/-- A value holding several borrows that the checker builds passes the overlap rule on its elements' loans. -/
theorem multi_step_ok {cap fl a a' r es} (ha : stepA cap fl multiOk a (.multi r es) = some a') :
    multiOk (es.map fun e => (e.2, (a.bor e.1).map (·.1))) = true := by
  simp only [stepA] at ha; split at ha
  · rename_i h; simp only [Bool.and_eq_true] at h; exact h.2
  · cases ha

/-- Rule 5 for arguments `i ≠ j` of an accepted call: if `i` can write, no loan of `i` may overlap one of `j`. -/
theorem callOk_get : ∀ {as : List Arg}, callOk as = true → ∀ {i j : Nat} {A B}, as[i]? = some A → as[j]? = some B → i ≠ j →
    (!A.mutable || noOv A B) = true
  | [], _, _, _, _, _, h, _, _ => by simp at h
  | a :: as, h, i, j, A, B, hi, hj, hne => by
    simp only [callOk, Bool.and_eq_true, List.all_eq_true] at h
    match i, j with
    | 0, 0 => exact absurd rfl hne
    | 0, j + 1 =>
      simp only [List.getElem?_cons_zero, Option.some.injEq, List.getElem?_cons_succ] at hi hj; subst hi
      have := h.1 B (List.mem_of_getElem? hj)
      simp only [compat, Bool.and_eq_true] at this; exact this.1
    | i + 1, 0 =>
      simp only [List.getElem?_cons_zero, Option.some.injEq, List.getElem?_cons_succ] at hi hj; subst hj
      have := h.1 A (List.mem_of_getElem? hi)
      simp only [compat, Bool.and_eq_true] at this; exact this.2
    | i + 1, j + 1 =>
      simp only [List.getElem?_cons_succ] at hi hj
      exact callOk_get h.2 hi hj (fun e => hne (by rw [e]))

/-- Rule 3 is conservative: if two places, one in each loan, are on the same base and one is at or inside
the other, the loans may overlap. This is the fact the overlap rule (and rule 5) rests on; it is proved
for the path model, not assumed. -/
theorem mayOv_conservative {cap l m p q} (hp : ConcC cap l.els p) (hq : ConcC cap m.els q)
    (hb : l.base = m.base) (h : p <+: q ∨ q <+: p) : mayOv l m = true := by
  simp [mayOv, hb, prefix_ov hp hq h]

theorem All2.get_left {α β} {R : α → β → Prop} : ∀ {l1 l2}, All2 R l1 l2 → ∀ {i : Nat} {x}, l1[i]? = some x →
    ∃ y, l2[i]? = some y ∧ R x y
  | _, _, .nil, _, _, h => by simp at h
  | _, _, .cons hr _, 0, _, h => by simp only [List.getElem?_cons_zero, Option.some.injEq] at h; subst h; exact ⟨_, rfl, hr⟩
  | _, _, .cons _ hs, i + 1, _, h => by simpa using hs.get_left (by simpa using h)

theorem All2.get_right {α β} {R : α → β → Prop} : ∀ {l1 l2}, All2 R l1 l2 → ∀ {i : Nat} {y}, l2[i]? = some y →
    ∃ x, l1[i]? = some x ∧ R x y
  | _, _, .nil, _, _, h => by simp at h
  | _, _, .cons hr _, 0, _, h => by simp only [List.getElem?_cons_zero, Option.some.injEq] at h; subst h; exact ⟨_, rfl, hr⟩
  | _, _, .cons _ hs, i + 1, _, h => by simpa using hs.get_right (by simpa using h)

theorem All2.length_eq {α β} {R : α → β → Prop} {l1 l2} (h : All2 R l1 l2) : l1.length = l2.length := by
  induction h with
  | nil => rfl
  | cons _ _ ih => simp [ih]

/-- The places `ts` the elements of a value point to at run time, each inside one of its element's loans
(what rule 2 gives every borrow: `ops_sound`, `evalA_sound`). -/
def Covers (cap : Nat) (es : List (ElemKind × List Loan)) (ts : List (Base × List CEl)) : Prop :=
  All2 (fun e t => ∃ L ∈ e.2, L.base = t.1 ∧ ConcC cap L.els t.2) es ts

/-- The elements are apart: the place of an element through which a write may move memory is neither at
nor inside the place of another element, and no other element's place is at or inside it. -/
def Apart (es : List (ElemKind × List Loan)) (ts : List (Base × List CEl)) : Prop :=
  ∀ (i j : Nat) (e : ElemKind × List Loan) (t u : Base × List CEl), i ≠ j → es[i]? = some e → e.1.moves = true → ts[i]? = some t → ts[j]? = some u →
    t.1 = u.1 → ¬ (t.2 <+: u.2 ∨ u.2 <+: t.2)

/-- The key lemma: a value built under the overlap rule has its elements apart at run time, wherever
they point, as long as each points inside its own loans. -/
theorem multiOk_apart {cap es ts} (hok : multiOk es = true) (hc : Covers cap es ts) : Apart es ts := by
  intro i j e t u hij he hm ht hu hb hp
  obtain ⟨e', he', L, hL, hLb, hLc⟩ := hc.get_right ht
  rw [he] at he'; cases he'
  obtain ⟨f, hf, L', hL', hLb', hLc'⟩ := hc.get_right hu
  have h5 := callOk_get (A := ⟨e.1.moves, e.2⟩) (B := ⟨f.1.moves, f.2⟩) hok
    (by simp [List.getElem?_map, he]) (by simp [List.getElem?_map, hf]) hij
  simp only [hm, Bool.not_true, Bool.false_or, noOv, List.all_eq_true] at h5
  have := h5 L hL L' hL'
  rw [mayOv_conservative hLc hLc' (hLb.trans (hb.trans hLb'.symm)) hp] at this
  cases this

theorem StepW.mono {W W' : Base → List CEl → Heap → Heap → Prop} (hW : ∀ {b p h h'}, W b p h h' → W' b p h h')
    {s i s'} (h : StepW W s i s') : StepW W' s i s' := by
  cases h with
  | bor he => exact .bor he
  | modify he hm hw => exact .modify he hm (hW hw)
  | endScope => exact .endScope
  | enterScope => exact .enterScope
  | use => exact .use
  | multi => exact .multi
  | outFlow => exact .outFlow
  | suspend hn => exact .suspend hn

theorem BadW.mono {W W' : Base → List CEl → Heap → Heap → Prop} (hW : ∀ {b p h h'}, W b p h h' → W' b p h h')
    {s is} (h : BadW W s is) : BadW W' s is := by
  induction h with
  | use hx hd => exact .use hx hd
  | deref hi hx hd => exact .deref hi hx hd
  | step hs _ ih => exact .step (hs.mono hW) ih

/-- If the function's picture of its places is right (`Faithful`), its checked body never uses a dangling
borrow at run time. -/
theorem callee_sound {cap body σ R} (hc : check cap body = true) (hf : Faithful σ R) (h : Heap) :
    ¬ BadW (RealW σ R) (CSt.init (h.view σ)) body := fun hb =>
  check_sound hc _ (hb.mono fun ⟨_, _, e1, e2, hw⟩ => e1 ▸ e2 ▸ hf _ _ _ _ hw)

theorem underBuf_prefix {p q : List CEl} (h : UnderBuf p q) : p <+: q := by
  obtain ⟨m, k, n, rfl⟩ := h; exact ⟨_, rfl⟩

theorem underBuf_cancel {T r1 r2 : List CEl} (h : UnderBuf (T ++ r1) (T ++ r2)) : UnderBuf r1 r2 := by
  obtain ⟨m, k, n, he⟩ := h
  rw [List.append_assoc] at he
  exact ⟨m, k, n, List.append_cancel_left he⟩

theorem underBuf_cons {x : CEl} {r1 r2} (h : UnderBuf r1 r2) : UnderBuf (x :: r1) (x :: r2) := by
  obtain ⟨m, k, n, rfl⟩ := h; exact ⟨m, k, n, rfl⟩

theorem underBuf_cons_cancel {x y : CEl} {r1 r2} (h : UnderBuf (x :: r1) (y :: r2)) : x = y ∧ UnderBuf r1 r2 := by
  obtain ⟨m, k, n, he⟩ := h
  simp only [List.cons_append, List.cons.injEq] at he
  exact ⟨he.1.symm, m, k, n, he.2⟩

/-- What the overlap rule gives the function, seen through `σ`: a real write through element `i`, if a
write through it may move memory, moves no place reached through another element `j`. -/
def ElemsApart (σ : Base → List CEl → Base × List CEl) (pb : Base) (ks : List ElemKind) : Prop :=
  ∀ i j k r1 r2, i ≠ j → ks[i]? = some k → k.moves = true →
    (σ pb (.elem i :: r1)).1 = (σ pb (.elem j :: r2)).1 → ¬ UnderBuf (σ pb (.elem i :: r1)).2 (σ pb (.elem j :: r2)).2

/-- With the elements apart, a real write the function makes moves the place of `(b', q)` only where a
write at `(b, p)` may move `(b', q)`. Two places through one element: steps below the element are steps
below its place. Through two different elements: a write through an element that moves nothing moves
nothing; through one that may move memory, the elements are apart. Every other pair: the standing
assumption. -/
theorem moved_reflects {σ pb ks b p b' q h h'} (hap : ElemsApart σ pb ks) (he : ElemsAt σ pb ks.length)
    (hs : Standing σ pb ks.length) (hw : RealWrite σ pb ks b p h h')
    (hne : h'.addr (σ b' q).1 (σ b' q).2 ≠ h.addr (σ b' q).1 (σ b' q).2) : b' = b ∧ UnderBuf p q := by
  obtain ⟨hb, hu⟩ := write_moves hw.1 hne
  by_cases hth : ThruElem pb ks.length b p ∧ ThruElem pb ks.length b' q
  · obtain ⟨⟨rfl, i, r1, hi, rfl⟩, ⟨rfl, j, r2, hj, rfl⟩⟩ := hth
    by_cases hij : i = j
    · subst hij
      obtain ⟨B, T, hT⟩ := he i hi
      rw [hT, hT] at hu
      exact ⟨rfl, underBuf_cons (underBuf_cancel hu)⟩
    · exfalso
      have hei : ks[i]? = some ks[i] := List.getElem?_eq_getElem hi
      obtain ⟨hm, hn⟩ := hw.2 i r1 _ rfl rfl hei
      cases ho : ks[i].owns
      · exact hne (hn ho _ _)
      · exact hap i j _ r1 r2 hij hei (by simp [ElemKind.moves, hm, ho]) hb.symm hu
  · exact hs b p b' q hth hb hu

/-- (e) With the elements apart, the function's picture is right: every real write, seen through `σ`, is
a `Write` at the place the function named. -/
theorem multi_faithful {σ pb ks} (hap : ElemsApart σ pb ks) (he : ElemsAt σ pb ks.length)
    (hs : Standing σ pb ks.length) : Faithful σ (RealWrite σ pb ks) := by
  intro b p h h' hw
  refine ⟨fun b' q hn => ⟨Classical.byContradiction fun hne => ?_, rfl⟩,
    fun q hn => Classical.byContradiction fun hne => ?_⟩
  · obtain ⟨rfl, hu⟩ := moved_reflects hap he hs hw hne
    exact hn ⟨rfl, underBuf_prefix hu⟩
  · exact hn (moved_reflects hap he hs hw hne).2

/-- (e) A function given a value whose elements are apart, whose body the checker accepts, never uses a
dangling borrow at run time, under the standing assumption. -/
theorem callee_sound_multi {cap body σ pb ks} (hc : check cap body = true) (hap : ElemsApart σ pb ks)
    (he : ElemsAt σ pb ks.length) (hs : Standing σ pb ks.length) (h : Heap) :
    ¬ BadW (RealW σ (RealWrite σ pb ks)) (CSt.init (h.view σ)) body :=
  callee_sound hc (multi_faithful hap he hs) h

theorem atElems_elemsAt (pb ts) : ElemsAt (atElems pb ts) pb ts.length := by
  intro k hk
  refine ⟨ts[k].1, .fld 1 :: ts[k].2, fun r => ?_⟩
  simp [atElems, List.getElem?_eq_getElem hk]

/-- Under `atElems`, a place is the function's own (`fld 0`) or reached through an element (`fld 1`). -/
theorem atElems_cases (pb ts b c) : (atElems pb ts b c = (b, .fld 0 :: c) ∧ ¬ ThruElem pb ts.length b c) ∨
    (ThruElem pb ts.length b c ∧ ∃ B T, atElems pb ts b c = (B, .fld 1 :: T)) := by
  match c with
  | [] => exact .inl ⟨rfl, fun ⟨_, _, _, _, he⟩ => by simp at he⟩
  | .fld f :: r => exact .inl ⟨rfl, fun ⟨_, _, _, _, he⟩ => by simp at he⟩
  | .elem k :: r =>
    by_cases hb : b = pb
    · subst hb
      cases ht : ts[k]? with
      | none =>
        refine .inl ⟨by simp [atElems, ht], ?_⟩
        rintro ⟨-, k', r', hk, he⟩
        simp only [List.cons.injEq, CEl.elem.injEq] at he
        obtain ⟨rfl, rfl⟩ := he
        simp [List.getElem?_eq_getElem hk] at ht
      | some t =>
        have hk : k < ts.length := by
          rcases Nat.lt_or_ge k ts.length with h | h
          · exact h
          · simp [List.getElem?_eq_none h] at ht
        exact .inr ⟨⟨rfl, k, r, hk, rfl⟩, t.1, t.2 ++ r, by simp [atElems, ht]⟩
    · exact .inl ⟨by simp [atElems, hb], fun h => hb h.1⟩

/-- The standing assumption holds for `atElems`, whatever places `ts` the elements point to. -/
theorem atElems_standing (pb ts) : Standing (atElems pb ts) pb ts.length := by
  intro b p b' q hn hb hu
  rcases atElems_cases pb ts b p with ⟨hp, -⟩ | ⟨hpt, B, T, hp⟩ <;>
    rcases atElems_cases pb ts b' q with ⟨hq, -⟩ | ⟨hqt, B', T', hq⟩ <;> rw [hp, hq] at hb hu
  · exact ⟨hb, (underBuf_cons_cancel hu).2⟩
  · exact absurd (underBuf_cons_cancel hu).1 (by decide)
  · exact absurd (underBuf_cons_cancel hu).1 (by decide)
  · exact absurd ⟨hpt, hqt⟩ hn

/-- Elements apart as places (`Apart`) are apart through `atElems`. -/
theorem atElems_apart {pb es ts} (hap : Apart es ts) (hl : es.length = ts.length) :
    ElemsApart (atElems pb ts) pb (es.map (·.1)) := by
  intro i j k r1 r2 hij hk hm hb hu
  simp only [List.getElem?_map, Option.map_eq_some_iff] at hk; obtain ⟨e, he, rfl⟩ := hk
  have hi : i < ts.length := hl ▸ (List.getElem?_eq_some_iff.1 he).1
  have hti : ts[i]? = some ts[i] := List.getElem?_eq_getElem hi
  cases htj : ts[j]? with
  | none =>
    simp only [atElems, ↓reduceIte, hti, htj] at hu
    exact absurd (underBuf_cons_cancel hu).1 (by decide)
  | some u =>
    simp only [atElems, ↓reduceIte, hti, htj] at hb hu
    have hp := underBuf_prefix (underBuf_cons_cancel hu).2
    exact hap i j e _ u hij he hm hti htj hb
      (List.prefix_or_prefix_of_prefix ((List.prefix_append _ r1).trans hp) (List.prefix_append _ r2))

/-- (e) for `atElems`: a function given a value whose elements point to any places `ts`, each inside its
own loans, never uses a dangling borrow if the value passes the overlap rule and the body is accepted. -/
theorem callee_sound_atElems {cap body pb ts es} (hc : check cap body = true) (hok : multiOk es = true)
    (hcv : Covers cap es ts) (h : Heap) :
    ¬ BadW (RealW (atElems pb ts) (RealWrite (atElems pb ts) pb (es.map (·.1))))
      (CSt.init (h.view (atElems pb ts))) body := by
  have hl : (es.map (·.1)).length = ts.length := by simp [hcv.length_eq]
  exact callee_sound_multi hc (atElems_apart (multiOk_apart hok hcv) hcv.length_eq) (hl ▸ atElems_elemsAt pb ts)
    (hl ▸ atElems_standing pb ts) h

/-! ## (g) Range-for: a distinct element each pass

Pass `k` of `for (auto& x : c)` binds `x` to element `k` of `c` (`idx k`, concretely `elem k`). Loans of
different passes, on a common field prefix, do not overlap (rule 3); the places inside them are apart; so a
container filled with a view of each pass's element passes the overlap rule, and a function given it is right
to treat its elements as distinct places (`multiOk_apart`, `call_bridge`). That `idx` steps keep rules 2 to 6
sound is the same `check_sound` and `program_sound`, now over paths with `idx`. -/

/-- Rule 3 on two loans of different passes, below a common field prefix: no overlap. -/
theorem ov_pass_ne : ∀ (fs : List Nat) {k k' : Nat} (p q : List El), k ≠ k' →
    ov (fs.map .fld ++ .idx k :: p) (fs.map .fld ++ .idx k' :: q) = false
  | [], _, _, p, q, h => by simp [ov, h]
  | f :: fs, _, _, p, q, h => by simp [ov, ov_pass_ne fs p q h]

/-- Distinct pass indices give apart places: a place inside a loan of pass `k` is neither at nor inside a
place inside a loan of pass `k'`. -/
theorem pass_apart {cap} {fs : List Nat} {k k' p q t u} (hkk : k ≠ k') (ht : ConcC cap (fs.map El.fld ++ .idx k :: p) t)
    (hu : ConcC cap (fs.map El.fld ++ .idx k' :: q) u) : ¬ (t <+: u ∨ u <+: t) := fun h => by
  have := prefix_ov ht hu h
  rw [ov_pass_ne fs p q hkk] at this
  cases this

/-- The elements of a container filled with one view per pass (`views.push_back(std::span(x))`): pass `k`'s
loan is `c.f….[k].p`. -/
def passElems (kd : ElemKind) (c : Base) (fs : List Nat) (p : List El) (ks : List Nat) : List (ElemKind × List Loan) :=
  ks.map fun k => (kd, [⟨c, fs.map .fld ++ .idx k :: p⟩])

/-- (g) Views of the elements of distinct passes pass the overlap rule, whatever their kind. -/
theorem passes_multiOk (kd : ElemKind) (c : Base) (fs : List Nat) (p : List El) :
    ∀ {ks : List Nat}, ks.Nodup → multiOk (passElems kd c fs p ks) = true
  | [], _ => rfl
  | k :: ks, h => by
    have ih := passes_multiOk kd c fs p (List.nodup_cons.1 h).2
    simp only [multiOk, passElems, List.map_map, List.map_cons, callOk, Bool.and_eq_true] at ih ⊢
    refine ⟨List.all_eq_true.2 fun y hy => ?_, ih⟩
    simp only [List.mem_map, Function.comp] at hy
    obtain ⟨k', hk', rfl⟩ := hy
    have hne : k ≠ k' := fun e => (List.nodup_cons.1 h).1 (e ▸ hk')
    simp [compat, noOv, mayOv, ov_pass_ne fs p p hne, ov_pass_ne fs p p (Ne.symm hne)]

/-- (g) So, wherever each view points inside its own loans, the views are apart at run time. -/
theorem passes_apart {cap kd c fs p ks ts} (h : ks.Nodup) (hc : Covers cap (passElems kd c fs p ks) ts) :
    Apart (passElems kd c fs p ks) ts :=
  multiOk_apart (passes_multiOk kd c fs p h) hc

/-- (g) A change to `c` itself (which may reallocate, so the element a later pass reaches is no longer
where the earlier passes' loans point) invalidates the loop's iterator `c.*` (rule 4): the next pass's use of
it is rejected. -/
theorem modify_range_kills_iter (cap : Nat) (c : Base) (fs : List Nat) :
    flag cap ⟨c, fs.map .fld ++ [.star]⟩ ⟨c, fs.map .fld⟩ = true := by
  have hov : ∀ fs : List Nat, ov (fs.map El.fld ++ [.star]) (fs.map .fld) = true := by
    intro fs; induction fs with
    | nil => rfl
    | cons f fs ih => simp [ov, ih]
  have hhit : ∀ fs : List Nat, hit (fs.map El.fld ++ [.star]) (fs.map .fld) = true := by
    intro fs; induction fs with
    | nil => rfl
    | cons f fs ih => simp [hit, ih]
  simp [flag, mayOv, hov, hhit]

/-- (g) Changing element `x` (`x.push_back(1)`, a write at `c.[k]`) does not invalidate the iterator. -/
theorem modify_elem_keeps_iter (k : Nat) (fs : List Nat) :
    hit (fs.map .fld ++ [.star]) (fs.map .fld ++ [.idx k]) = false := by
  induction fs with
  | nil => rfl
  | cons f fs ih => simp [hit, ih]

end SafeCxx
