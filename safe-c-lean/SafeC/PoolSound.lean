-- Soundness of typed pools: a program the checker accepts under H1-H5 never reaches UB, so it never loads
-- or stores through a pointer into a dead or reset pool and never reads a freed object through a pool block.
-- Calls may pass one pointer for several parameters (no exclusivity).
import SafeC.Pool

namespace SafeC.Pool

variable {A A' B : Ctx}

/-! ## Invariants

A pool-tagged pointer is valid while its block's pool is in the epoch the
block was allocated in (`PtrOk`). The heap invariant says a block's fields
point only into the same pool and epoch (H2, H4), which is why destroying or
resetting a pool can only end pointers that are tagged with it. The frame
invariant ties each local's static type to its value; `base` is the first
pool id the frame may own, so pools below it (the callers') are never ended
by this frame. -/

def PtrOk (st : St) (i : Nat) (v : Val) : Prop :=
  v = .null ∨ (∃ n, v = .int n) ∨
  ∃ b, v = .ptr b ∧ b < st.nb ∧ (st.bk b).pool = i ∧ (st.bk b).epoch = (st.pl i).epoch

def FldOk (st : St) (b : Nat) (v : Val) : Prop :=
  v = .null ∨ (∃ n, v = .int n) ∨
  ∃ b', v = .ptr b' ∧ b' < st.nb ∧ (st.bk b').pool = (st.bk b).pool ∧ (st.bk b').epoch = (st.bk b).epoch

structure HInv (st : St) : Prop where
  stat : st.pl 0 = ⟨true, 0⟩
  np1 : 1 ≤ st.np
  fld : ∀ b, b < st.nb → ∀ f, FldOk st b ((st.bk b).fld f)
  cnt : ∀ b, b < st.nb → ∃ c, (st.bk b).fld 0 = .int c ∧ c ≤ (st.bk b).len
  gl : ∀ g, PtrOk st 0 (st.gl g)
  sf : ∀ b s, PtrOk st 0 (st.sf b s)

def TyOk (A : Ctx) (st : St) : Ty → Val → Prop
  | .none, _ => True
  | .int, v => ∃ n, v = .int n
  | .own, _ => False
  | .bor, _ => False
  | .ptr .stat, v => PtrOk st 0 v
  | .ptr (.pv p), v => (A.ty p).isPool = true ∧ ∀ i, st.ρ p = .pool i → PtrOk st i v

structure FInv (base : Nat) (A : Ctx) (st : St) : Prop where
  base1 : 1 ≤ base
  baseNp : base ≤ st.np
  own : ∀ x, A.ty x = .own → ∃ i, st.ρ x = .pool i ∧ (st.pl i).live = true ∧ base ≤ i ∧ i < st.np
  ownU : ∀ x y, A.ty x = .own → A.ty y = .own → st.ρ x = st.ρ y → x = y
  bor : ∀ x, A.ty x = .bor → ∃ i, st.ρ x = .pool i ∧ (st.pl i).live = true ∧ i < base
  val : ∀ x, (A.ty x).isPool = false → TyOk A st (A.ty x) (st.ρ x)

/-- What a frame's run leaves alone: the pools below `base` and every
existing block's pool and epoch. -/
structure Ext (base : Nat) (st st' : St) : Prop where
  pl : ∀ i, i < base → st'.pl i = st.pl i
  nb : st.nb ≤ st'.nb
  np : st.np ≤ st'.np
  bk : ∀ b, b < st.nb → (st'.bk b).pool = (st.bk b).pool ∧ (st'.bk b).epoch = (st.bk b).epoch

theorem Ext.refl : Ext base st st := ⟨fun _ _ => rfl, Nat.le_refl _, Nat.le_refl _, fun _ _ => ⟨rfl, rfl⟩⟩

theorem Ext.of_eq (hpl : st'.pl = st.pl) (hnb : st'.nb = st.nb) (hnp : st'.np = st.np)
    (hbk : st'.bk = st.bk) : Ext base st st' :=
  ⟨fun _ _ => by rw [hpl], by rw [hnb]; exact Nat.le_refl _, by rw [hnp]; exact Nat.le_refl _,
   fun _ _ => by rw [hbk]; exact ⟨rfl, rfl⟩⟩

theorem Ext.trans (e1 : Ext base s1 s2) (e2 : Ext base s2 s3) : Ext base s1 s3 :=
  ⟨fun i hi => by rw [e2.pl i hi, e1.pl i hi], Nat.le_trans e1.nb e2.nb, Nat.le_trans e1.np e2.np,
   fun b hb => by
    obtain ⟨a1, a2⟩ := e1.bk b hb
    obtain ⟨b1, b2⟩ := e2.bk b (Nat.lt_of_lt_of_le hb e1.nb)
    exact ⟨b1.trans a1, b2.trans a2⟩⟩

theorem Ext.mono (e : Ext base' st st') (h : base ≤ base') : Ext base st st' :=
  ⟨fun i hi => e.pl i (Nat.lt_of_lt_of_le hi h), e.nb, e.np, e.bk⟩

/-! ## Basic lemmas -/

theorem pool_of (h : FInv base A st) (hp : (A.ty p).isPool = true) :
    ∃ i, st.ρ p = .pool i ∧ (st.pl i).live = true ∧ i < st.np := by
  cases hA : A.ty p <;> simp [hA, Ty.isPool] at hp
  · obtain ⟨i, h1, h2, _, h4⟩ := h.own p hA
    exact ⟨i, h1, h2, h4⟩
  · obtain ⟨i, h1, h2, h3⟩ := h.bor p hA
    exact ⟨i, h1, h2, Nat.lt_of_lt_of_le h3 h.baseNp⟩

theorem ptrOk_mono (h : PtrOk st i v) (hi : st'.pl i = st.pl i) (hnb : st.nb ≤ st'.nb)
    (hbk : ∀ b, b < st.nb → (st'.bk b).pool = (st.bk b).pool ∧ (st'.bk b).epoch = (st.bk b).epoch) :
    PtrOk st' i v := by
  rcases h with h | ⟨n, h⟩ | ⟨b, rfl, hb, hp, he⟩
  · exact Or.inl h
  · exact Or.inr (Or.inl ⟨n, h⟩)
  · obtain ⟨h1, h2⟩ := hbk b hb
    exact Or.inr (Or.inr ⟨b, rfl, Nat.lt_of_lt_of_le hb hnb, by rw [h1, hp], by rw [h2, he, hi]⟩)

theorem fldOk_mono (h : FldOk st b v) (hb : b < st.nb) (hnb : st.nb ≤ st'.nb)
    (hbk : ∀ b, b < st.nb → (st'.bk b).pool = (st.bk b).pool ∧ (st'.bk b).epoch = (st.bk b).epoch) :
    FldOk st' b v := by
  rcases h with h | ⟨n, h⟩ | ⟨b', rfl, hb', hp, he⟩
  · exact Or.inl h
  · exact Or.inr (Or.inl ⟨n, h⟩)
  · obtain ⟨h1, h2⟩ := hbk b' hb'
    obtain ⟨g1, g2⟩ := hbk b hb
    exact Or.inr (Or.inr ⟨b', rfl, Nat.lt_of_lt_of_le hb' hnb, by rw [h1, hp, g1], by rw [h2, he, g2]⟩)

theorem tyOk_heap (h : FInv base A st) (hρ : st'.ρ = st.ρ) (e : Ext st.np st st') (ht : TyOk A st T v) :
    TyOk A st' T v := by
  match T, ht with
  | .none, _ => trivial
  | .int, ht => exact ht
  | .own, ht => exact ht
  | .bor, ht => exact ht
  | .ptr .stat, ht => exact ptrOk_mono ht (e.pl 0 (Nat.lt_of_lt_of_le h.base1 h.baseNp)) e.nb e.bk
  | .ptr (.pv p), ⟨hp, hv⟩ =>
    refine ⟨hp, fun i hi => ?_⟩
    obtain ⟨j, hj, _, hjn⟩ := pool_of h hp
    rw [hρ, hj] at hi
    injection hi with hi
    subst hi
    exact ptrOk_mono (hv j hj) (e.pl j hjn) e.nb e.bk

/-- The heap moved on (allocation, stores, a callee) but the locals did not. -/
theorem finv_heap (h : FInv base A st) (hρ : st'.ρ = st.ρ) (e : Ext st.np st st') : FInv base A st' where
  base1 := h.base1
  baseNp := Nat.le_trans h.baseNp e.np
  own x hx := by
    obtain ⟨i, h1, h2, h3, h4⟩ := h.own x hx
    exact ⟨i, by rw [hρ, h1], by rw [e.pl i h4, h2], h3, Nat.lt_of_lt_of_le h4 e.np⟩
  ownU x y hx hy hxy := h.ownU x y hx hy (by rw [hρ] at hxy; exact hxy)
  bor x hx := by
    obtain ⟨i, h1, h2, h3⟩ := h.bor x hx
    exact ⟨i, by rw [hρ, h1], by rw [e.pl i (Nat.lt_of_lt_of_le h3 h.baseNp), h2], h3⟩
  val x hx := by rw [hρ]; exact tyOk_heap h hρ e (h.val x hx)

theorem ne_of_pool (hx : (A.ty x).isPool = false) (hp : (A.ty p).isPool = true) : p ≠ x := by
  rintro rfl; rw [hx] at hp; cases hp

theorem tyOk_set (hx : (A.ty x).isPool = false) (hT : TyOk A st T v) :
    TyOk (A.set x T') (st.setV x v') T v := by
  match T, hT with
  | .none, _ => trivial
  | .int, ht => exact ht
  | .own, ht => exact ht
  | .bor, ht => exact ht
  | .ptr .stat, ht => exact ht
  | .ptr (.pv p), ⟨hp, hv⟩ =>
    have hne := ne_of_pool hx hp
    refine ⟨by simp [Ctx.set, upd, hne, hp], fun i hi => ?_⟩
    simp [St.setV, upd, hne] at hi
    exact hv i hi

/-- Assign a scalar or pointer local. -/
theorem finv_set (h : FInv base A st) (hx : (A.ty x).isPool = false) (hT : T.isPool = false)
    (hv : TyOk A st T v) : FInv base (A.set x T) (st.setV x v) where
  base1 := h.base1
  baseNp := h.baseNp
  own z hz := by
    by_cases e : z = x
    · subst e; simp [Ctx.set, upd] at hz; subst hz; cases hT
    · simp [Ctx.set, upd, e] at hz; simpa [St.setV, upd, e] using h.own z hz
  ownU z y hz hy hzy := by
    by_cases e : z = x
    · subst e; simp [Ctx.set, upd] at hz; subst hz; cases hT
    by_cases e' : y = x
    · subst e'; simp [Ctx.set, upd] at hy; subst hy; cases hT
    simp [Ctx.set, upd, e, e'] at hz hy
    exact h.ownU z y hz hy (by simpa [St.setV, upd, e, e'] using hzy)
  bor z hz := by
    by_cases e : z = x
    · subst e; simp [Ctx.set, upd] at hz; subst hz; cases hT
    · simp [Ctx.set, upd, e] at hz; simpa [St.setV, upd, e] using h.bor z hz
  val z hz := by
    by_cases e : z = x
    · subst e
      have h1 : (A.set z T).ty z = T := by simp [Ctx.set, upd]
      have h2 : (st.setV z v).ρ z = v := by simp [St.setV, upd]
      rw [h1, h2]; exact tyOk_set hx hv
    · have h1 : (A.set x T).ty z = A.ty z := by simp [Ctx.set, upd, e]
      have h2 : (st.setV x v).ρ z = st.ρ z := by simp [St.setV, upd, e]
      rw [h1] at hz; rw [h1, h2]; exact tyOk_set hx (h.val z hz)

theorem tyOk_weaken (hT : TyOk A st T v) (hq : ∀ q, T = .ptr (.pv q) → (A'.ty q).isPool = true) :
    TyOk A' st T v := by
  match T, hT with
  | .none, _ => trivial
  | .int, hT => exact hT
  | .own, hT => exact hT
  | .bor, hT => exact hT
  | .ptr .stat, hT => exact hT
  | .ptr (.pv p), ⟨_, hv⟩ => exact ⟨hq p rfl, hv⟩

/-- Forgetting: some locals become `none`; a pointer that stays must keep its pool variable. -/
theorem finv_weaken (h : FInv base A st) (hw : ∀ z, A'.ty z = A.ty z ∨ A'.ty z = .none)
    (hq : ∀ z q, A'.ty z = .ptr (.pv q) → (A'.ty q).isPool = true) : FInv base A' st := by
  have same : ∀ z T, A'.ty z = T → T ≠ .none → A.ty z = T := by
    intro z T hz hT
    rcases hw z with e | e
    · rw [← e, hz]
    · rw [hz] at e; exact absurd e hT
  exact {
    base1 := h.base1
    baseNp := h.baseNp
    own := fun z hz => h.own z (same z _ hz (by decide))
    ownU := fun z y hz hy => h.ownU z y (same z _ hz (by decide)) (same y _ hy (by decide))
    bor := fun z hz => h.bor z (same z _ hz (by decide))
    val := fun z hz => by
      rcases hw z with e | e
      · rw [e] at hz ⊢
        exact tyOk_weaken (h.val z hz) (fun q hq' => hq z q (e.trans hq'))
      · rw [e]; trivial }

theorem kill_ty (A : Ctx) (p z : Nat) :
    (A.kill p).ty z = A.ty z ∨ (A.kill p).ty z = .none := by
  simp only [Ctx.kill]; split
  · exact Or.inr rfl
  · exact Or.inl rfl

theorem finv_kill (h : FInv base A st) : FInv base (A.kill p) st := by
  refine finv_weaken h (kill_ty A p) (fun z q hz => ?_)
  have hz' : A.ty z = .ptr (.pv q) := by
    simp only [Ctx.kill] at hz; split at hz
    · cases hz
    · exact hz
  have hpool := (h.val z (by rw [hz']; rfl))
  rw [hz'] at hpool
  have hq := hpool.1
  simp only [Ctx.kill]; split
  · rename_i e; rw [e] at hq; cases hq
  · exact hq

/-- Kill the pointers tagged `p` and drop `p` itself. -/
theorem finv_drop (h : FInv base A st) : FInv base ((A.kill p).set p .none) st := by
  have hk := finv_kill (p := p) h
  refine finv_weaken hk (fun z => ?_) (fun z q hz => ?_)
  · by_cases e : z = p
    · subst e; right; simp [Ctx.set, upd]
    · left; simp [Ctx.set, upd, e]
  · have ez : z ≠ p := by rintro rfl; simp [Ctx.set, upd] at hz
    simp [Ctx.set, upd, ez] at hz
    have hq : q ≠ p := by
      rintro rfl; simp only [Ctx.kill] at hz; split at hz
      · cases hz
      · rename_i e; exact e hz
    have hpool := hk.val z (by rw [hz]; rfl)
    rw [hz] at hpool
    simp [Ctx.set, upd, hq]; exact hpool.1

theorem meet_cases (a b : Ty) : (a.meet b = a ∧ a = b) ∨ a.meet b = .none := by
  unfold Ty.meet; split
  · left; exact ⟨rfl, by assumption⟩
  · right; rfl

theorem join_ty (A B : Ctx) (z : Nat) :
    (A.join B).ty z = .none ∨ ((A.join B).ty z = A.ty z ∧ A.ty z = B.ty z) := by
  simp only [Ctx.join]
  rcases meet_cases (A.ty z) (B.ty z) with ⟨hm, hab⟩ | hm
  · split
    · rename_i p heq
      split
      · right; rw [← heq, hm]; exact ⟨rfl, hab⟩
      · left; rfl
    · rename_i heq; right; rw [hm]; exact ⟨rfl, hab⟩
  · rw [hm]; left; rfl

theorem join_pool (A B : Ctx) (z q : Nat) (h : (A.join B).ty z = .ptr (.pv q)) :
    ((A.join B).ty q).isPool = true := by
  have hq : ((A.ty q).meet (B.ty q)).isPool = true := by
    revert h; simp only [Ctx.join]; split
    · rename_i p heq; split
      · intro h; injection h with h; injection h with h; subst h; assumption
      · intro h; cases h
    · rename_i heq; intro h; exact absurd h (heq q)
  simp only [Ctx.join]; split
  · rename_i p heq; rw [heq] at hq; cases hq
  · exact hq

theorem finv_join_l (h : FInv base A st) : FInv base (A.join B) st :=
  finv_weaken h (fun z => by rcases join_ty A B z with e | ⟨e, _⟩; exact Or.inr e; exact Or.inl e) (join_pool A B)

theorem finv_join_r (h : FInv base B st) : FInv base (A.join B) st :=
  finv_weaken h (fun z => by rcases join_ty A B z with e | ⟨e, e'⟩; exact Or.inr e; exact Or.inl (e.trans e')) (join_pool A B)

/-! ## Ending a pool

`destroy` and `reset` change pool `i` only. Nothing the frame still uses
points into it: the owner's tagged pointers were killed, other owners hold
other pools, and borrowed pools are below `base`. -/

theorem finv_pl (h : FInv base A st) (hi : base ≤ i)
    (hown : ∀ z, A.ty z = .own → st.ρ z = .pool i → ps.live = true)
    (hptr : ∀ z q, A.ty z = .ptr (.pv q) → st.ρ q ≠ .pool i) :
    FInv base A { st with pl := upd st.pl i ps } where
  base1 := h.base1
  baseNp := h.baseNp
  own z hz := by
    obtain ⟨j, h1, h2, h3, h4⟩ := h.own z hz
    refine ⟨j, h1, ?_, h3, h4⟩
    by_cases e : j = i
    · subst e; simp [upd]; exact hown z hz h1
    · simp [upd, e, h2]
  ownU := h.ownU
  bor z hz := by
    obtain ⟨j, h1, h2, h3⟩ := h.bor z hz
    have e : j ≠ i := by omega
    exact ⟨j, h1, by simp [upd, e, h2], h3⟩
  val z hz := by
    have hv := h.val z hz
    revert hv hz
    cases hA : A.ty z with
    | ptr t =>
      intro _ hv
      cases t with
      | stat =>
        have e : (0 : Nat) ≠ i := by have := h.base1; omega
        exact ptrOk_mono hv (by simp [upd, e]) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
      | pv q =>
        refine ⟨hv.1, fun j hj => ?_⟩
        have e : j ≠ i := by rintro rfl; exact hptr z q hA hj
        exact ptrOk_mono (hv.2 j hj) (by simp [upd, e]) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
    | _ => intro _ hv; exact hv

theorem hinv_pl (h : HInv st) (hi : 1 ≤ i) : HInv { st with pl := upd st.pl i ps } where
  stat := by have e : (0 : Nat) ≠ i := by omega
             show upd st.pl i ps 0 = _; rw [show upd st.pl i ps 0 = st.pl 0 by simp [upd, e]]; exact h.stat
  np1 := h.np1
  fld := h.fld
  cnt := h.cnt
  gl g := by
    have e : (0 : Nat) ≠ i := by omega
    exact ptrOk_mono (h.gl g) (by simp [upd, e]) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
  sf z s := by
    have e : (0 : Nat) ≠ i := by omega
    exact ptrOk_mono (h.sf z s) (by simp [upd, e]) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)

theorem ext_pl (hi : base ≤ i) : Ext base st { st with pl := upd st.pl i ps } :=
  ⟨fun j hj => by have e : j ≠ i := by omega
                  simp [upd, e], Nat.le_refl _, Nat.le_refl _, fun _ _ => ⟨rfl, rfl⟩⟩

/-- No pointer the frame still holds is tagged with a pool variable that holds pool `i`,
when `p` owns `i` and its pointers are gone. -/
theorem no_ptr_into (h : FInv base A st) (hp : A.ty p = .own) (hρ : st.ρ p = .pool i)
    (hA' : ∀ z q, A'.ty z = .ptr (.pv q) → q ≠ p ∧ A.ty z = .ptr (.pv q)) :
    ∀ z q, A'.ty z = .ptr (.pv q) → st.ρ q ≠ .pool i := by
  intro z q hz hq
  obtain ⟨hne, hz'⟩ := hA' z q hz
  have hpool := h.val z (by rw [hz']; rfl)
  rw [hz'] at hpool
  have hqp := hpool.1
  cases hAq : A.ty q <;> rw [hAq] at hqp <;> try cases hqp
  · exact hne (h.ownU q p hAq hp (by rw [hq, hρ]))
  · obtain ⟨j, h1, _, h3⟩ := h.bor q hAq
    obtain ⟨_, _, _, h4, _⟩ := h.own p hp
    rw [hq] at h1; injection h1 with h1; subst h1
    obtain ⟨k, hk, _, hk2, _⟩ := h.own p hp
    rw [hρ] at hk; injection hk with hk; subst hk; omega

theorem kill_ptr (A : Ctx) (p z q : Nat) (h : (A.kill p).ty z = .ptr (.pv q)) :
    q ≠ p ∧ A.ty z = .ptr (.pv q) := by
  simp only [Ctx.kill] at h; split at h
  · cases h
  · rename_i e; exact ⟨by rintro rfl; exact e h, h⟩

/-! ## The heap after a store or an allocation -/

theorem setF_meta (st : St) (b f z : Nat) (v : Val) :
    ((st.setF b f v).bk z).pool = (st.bk z).pool ∧ ((st.setF b f v).bk z).epoch = (st.bk z).epoch ∧
    ((st.setF b f v).bk z).len = (st.bk z).len := by
  simp only [St.setF, upd]; split
  · rename_i e; subst e; exact ⟨rfl, rfl, rfl⟩
  · exact ⟨rfl, rfl, rfl⟩

theorem ext_setF : Ext base st (st.setF b f v) :=
  ⟨fun _ _ => rfl, Nat.le_refl _, Nat.le_refl _, fun z _ => ⟨(setF_meta st b f z v).1, (setF_meta st b f z v).2.1⟩⟩

theorem hinv_setF (h : HInv st) (hb : b < st.nb) (hv : FldOk st b v)
    (h0 : f = 0 → ∃ c, v = .int c ∧ c ≤ (st.bk b).len) : HInv (st.setF b f v) where
  stat := h.stat
  np1 := h.np1
  fld z hz g := by
    have hbk := fun z (_ : z < st.nb) => (⟨(setF_meta st b f z v).1, (setF_meta st b f z v).2.1⟩ :
      ((st.setF b f v).bk z).pool = (st.bk z).pool ∧ ((st.setF b f v).bk z).epoch = (st.bk z).epoch)
    by_cases e : z = b ∧ g = f
    · obtain ⟨rfl, rfl⟩ := e
      have : ((st.setF z g v).bk z).fld g = v := by simp [St.setF, upd]
      rw [this]; exact fldOk_mono hv hz (Nat.le_refl _) hbk
    · have : ((st.setF b f v).bk z).fld g = (st.bk z).fld g := by
        simp only [St.setF, upd]; split
        · rename_i ez; subst ez
          have : g ≠ f := fun eg => e ⟨rfl, eg⟩
          simp [upd, this]
        · rfl
      rw [this]; exact fldOk_mono (h.fld z hz g) hz (Nat.le_refl _) hbk
  cnt z hz := by
    rw [(setF_meta st b f z v).2.2]
    by_cases e : z = b ∧ f = 0
    · obtain ⟨rfl, rfl⟩ := e
      have : ((st.setF z 0 v).bk z).fld 0 = v := by simp [St.setF, upd]
      rw [this]; exact h0 rfl
    · have : ((st.setF b f v).bk z).fld 0 = (st.bk z).fld 0 := by
        simp only [St.setF, upd]; split
        · rename_i ez; subst ez
          have : (0 : Nat) ≠ f := fun eg => e ⟨rfl, eg.symm⟩
          simp [upd, this]
        · rfl
      rw [this]; exact h.cnt z hz
  gl g := ptrOk_mono (h.gl g) rfl (Nat.le_refl _) (fun z _ => ⟨(setF_meta st b f z v).1, (setF_meta st b f z v).2.1⟩)
  sf z s := ptrOk_mono (h.sf z s) rfl (Nat.le_refl _) (fun z _ => ⟨(setF_meta st b f z v).1, (setF_meta st b f z v).2.1⟩)

theorem newBlk_old (st : St) (i n z : Nat) (hz : z < st.nb) : (st.newBlk i n).bk z = st.bk z := by
  have : z ≠ st.nb := by omega
  simp [St.newBlk, upd, this]

theorem ext_newBlk : Ext base st (st.newBlk i n) :=
  ⟨fun _ _ => rfl, Nat.le_succ _, Nat.le_refl _, fun z hz => by rw [newBlk_old st i n z hz]; exact ⟨rfl, rfl⟩⟩

theorem hinv_newBlk (h : HInv st) : HInv (st.newBlk i n) where
  stat := h.stat
  np1 := h.np1
  fld z hz g := by
    have hbk := fun z (hz : z < st.nb) => (by rw [newBlk_old st i n z hz]; exact ⟨rfl, rfl⟩ :
      ((st.newBlk i n).bk z).pool = (st.bk z).pool ∧ ((st.newBlk i n).bk z).epoch = (st.bk z).epoch)
    by_cases e : z = st.nb
    · subst e
      have : (st.newBlk i n).bk st.nb = ⟨i, (st.pl i).epoch, n, fun f => if f = 0 then .int n else .null⟩ := by
        simp [St.newBlk, upd]
      rw [this]; dsimp only; split
      · exact Or.inr (Or.inl ⟨n, rfl⟩)
      · exact Or.inl rfl
    · have hz' : z < st.nb := by simp [St.newBlk] at hz; omega
      rw [newBlk_old st i n z hz']
      exact fldOk_mono (h.fld z hz' g) hz' (Nat.le_succ _) hbk
  cnt z hz := by
    by_cases e : z = st.nb
    · subst e
      exact ⟨n, by simp [St.newBlk, upd], by simp [St.newBlk, upd]⟩
    · have hz' : z < st.nb := by simp [St.newBlk] at hz; omega
      rw [newBlk_old st i n z hz']; exact h.cnt z hz'
  gl g := ptrOk_mono (h.gl g) rfl (Nat.le_succ _) (fun z hz => by rw [newBlk_old st i n z hz]; exact ⟨rfl, rfl⟩)
  sf z s := ptrOk_mono (h.sf z s) rfl (Nat.le_succ _) (fun z hz => by rw [newBlk_old st i n z hz]; exact ⟨rfl, rfl⟩)

/-! ## Pointer locals reach live blocks -/

theorem ptr_facts (hf : FInv base A st) (hh : HInv st) (hx : A.ty x = .ptr t) (hv : st.ρ x = .ptr b) :
    st.alive b = true ∧ b < st.nb ∧ (∀ v, FldOk st b v → TyOk A st (.ptr t) v) ∧
    (∀ v, TyOk A st (.ptr t) v → FldOk st b v) := by
  have hval := hf.val x (by rw [hx]; rfl)
  rw [hx, hv] at hval
  -- `i` is the pool of the tag, which is live.
  have key : ∃ i, (st.pl i).live = true ∧ (st.bk b).pool = i ∧ (st.bk b).epoch = (st.pl i).epoch ∧ b < st.nb ∧
      (∀ v, PtrOk st i v → TyOk A st (.ptr t) v) ∧ (∀ v, TyOk A st (.ptr t) v → PtrOk st i v) := by
    cases t with
    | stat =>
      rcases hval with h | ⟨_, h⟩ | ⟨b', h, hb, hp, he⟩ <;> try cases h
      exact ⟨0, by rw [hh.stat], hp, he, hb, fun v hv => hv, fun v hv => hv⟩
    | pv p =>
      obtain ⟨hp, hpv⟩ := hval
      obtain ⟨i, hi, hl, _⟩ := pool_of hf hp
      rcases hpv i hi with h | ⟨_, h⟩ | ⟨b', h, hb, hpb, he⟩ <;> try cases h
      refine ⟨i, hl, hpb, he, hb, fun v hv => ⟨hp, fun j hj => ?_⟩, fun v hv => hv.2 i hi⟩
      rw [hi] at hj; injection hj with hj; subst hj; exact hv
  obtain ⟨i, hl, hp, he, hb, to, fr⟩ := key
  refine ⟨by simp [St.alive, hb, hp, hl, he], hb, fun v hv => to v ?_, fun v hv => ?_⟩
  · rcases hv with h | h | ⟨b', h, hb', hp', he'⟩
    · exact Or.inl h
    · exact Or.inr (Or.inl h)
    · exact Or.inr (Or.inr ⟨b', h, hb', by rw [hp', hp], by rw [he', he]⟩)
  · rcases fr v hv with h | h | ⟨b', h, hb', hp', he'⟩
    · exact Or.inl h
    · exact Or.inr (Or.inl h)
    · exact Or.inr (Or.inr ⟨b', h, hb', by rw [hp', hp], by rw [he', he]⟩)

/-! ## The checker keeps borrowed handles -/

theorem set_bor (hx : (A.ty x).isPool = false) (hz : A.ty z = .bor) : (A.set x T).ty z = .bor := by
  have : z ≠ x := by rintro rfl; rw [hz] at hx; cases hx
  simp [Ctx.set, upd, this, hz]

theorem kill_bor (hz : A.ty z = .bor) : (A.kill p).ty z = .bor := by
  simp [Ctx.kill, hz]

theorem chk_bor : ∀ (s : Stmt) (A A' : Ctx), chk Rules.full P A s = some A' →
    ∀ z, A.ty z = .bor → A'.ty z = .bor := by
  intro s
  induction s with
  | seq a b iha ihb =>
    intro A A' hc z hz
    simp only [chk] at hc
    cases ha : chk Rules.full P A a with
    | none => simp [ha] at hc
    | some A1 => simp [ha] at hc; exact ihb A1 A' hc z (iha A A1 ha z hz)
  | branch c a b iha ihb =>
    intro A A' hc z hz
    simp only [chk] at hc
    cases ha : chk Rules.full P A a with
    | none => simp [ha] at hc
    | some A1 =>
      cases hb : chk Rules.full P A b with
      | none => simp [ha, hb] at hc
      | some A2 =>
        simp [ha, hb] at hc; subst hc
        have h1 := iha A A1 ha z hz
        have h2 := ihb A A2 hb z hz
        simp [Ctx.join, Ty.meet, h1, h2]
  | _ =>
    intro A A' hc z hz
    simp only [chk] at hc
    repeat' split at hc
    all_goals first
      | (cases hc; done)
      | (injection hc with hc; subst hc
         first
          | exact hz
          | (simp only [Ctx.set, Ctx.kill, Ctx.endP, Rules.full, upd]; split <;> simp_all [Ty.isPool, Ctx.mayEnd, Rules.full]))


/-! ## The run -/

/-- What a statement guarantees: no UB, and on a normal exit the
invariants hold for the checker's result, the caller's pools are untouched
and borrowed handles keep their values. -/
def Post (base : Nat) (A A' : Ctx) (st : St) : Out → Prop
  | .ok st' => FInv base A' st' ∧ HInv st' ∧ Ext base st st' ∧ ∀ x, A.ty x = .bor → st'.ρ x = st.ρ x
  | .ub _ => False
  | _ => True

theorem post_then {o : Out} {k : St → Out} (h1 : Post base A A1 st o)
    (hb : ∀ x, A.ty x = .bor → A1.ty x = .bor)
    (h2 : ∀ st1, FInv base A1 st1 → HInv st1 → Post base A1 A' st1 (k st1)) :
    Post base A A' st (o.then k) := by
  cases o with
  | ok st1 =>
    obtain ⟨f1, hh1, e1, b1⟩ := h1
    have h := h2 st1 f1 hh1
    simp only [Out.then]
    revert h
    generalize k st1 = o2
    cases o2 with
    | ok st2 =>
      exact fun ⟨f2, hh2, e2, b2⟩ => ⟨f2, hh2, e1.trans e2, fun x hx => by rw [b2 x (hb x hx), b1 x hx]⟩
    | ub _ => exact fun h => h
    | trap => exact fun _ => trivial
    | outOfFuel => exact fun _ => trivial
  | ub _ => exact h1.elim
  | trap => trivial
  | outOfFuel => trivial

theorem post_weaken {o : Out} (h : Post base A A1 st o) (hw : ∀ st', FInv base A1 st' → FInv base A2 st') :
    Post base A A2 st o := by
  cases o with
  | ok st' => exact ⟨hw st' h.1, h.2.1, h.2.2.1, h.2.2.2⟩
  | ub _ => exact h.elim
  | trap => trivial
  | outOfFuel => trivial

theorem post_trans {o : Out} (h1 : Post base A A st (.ok st1)) (h2 : Post base A A' st1 o) :
    Post base A A' st o := by
  cases o with
  | ok st2 =>
    obtain ⟨_, _, e1, b1⟩ := h1
    obtain ⟨f2, hh2, e2, b2⟩ := h2
    exact ⟨f2, hh2, e1.trans e2, fun x hx => by rw [b2 x hx, b1 x hx]⟩
  | ub _ => exact h2.elim
  | trap => trivial
  | outOfFuel => trivial

theorem post_setV (hf : FInv base A st) (hh : HInv st) (hx : (A.ty x).isPool = false)
    (hT : T.isPool = false) (hv : TyOk A st T v) : Post base A (A.set x T) st (.ok (st.setV x v)) :=
  ⟨finv_set hf hx hT hv, ⟨hh.stat, hh.np1, hh.fld, hh.cnt, hh.gl, hh.sf⟩, Ext.of_eq rfl rfl rfl rfl, fun z hz => by
    have : z ≠ x := by rintro rfl; rw [hz] at hx; cases hx
    simp [St.setV, upd, this]⟩

theorem post_heap (hf : FInv base A st) (e : Ext st.np st st') (hρ : st'.ρ = st.ρ) (hh : HInv st') :
    Post base A A st (.ok st') :=
  ⟨finv_heap hf hρ e, hh, e.mono hf.baseNp, fun x _ => by rw [hρ]⟩

theorem post_withBlk {k : Nat → Out} (hf : FInv base A st) (hh : HInv st) (hx : A.ty x = .ptr t)
    (hk : ∀ b, st.ρ x = .ptr b → b < st.nb → (∀ v, FldOk st b v → TyOk A st (.ptr t) v) →
      (∀ v, TyOk A st (.ptr t) v → FldOk st b v) → Post base A A' st (k b)) :
    Post base A A' st (withBlk st x k) := by
  unfold withBlk
  cases hv : st.ρ x <;> try trivial
  rename_i b
  obtain ⟨hal, hb, h1, h2⟩ := ptr_facts hf hh hx hv
  simp only [hal, ↓reduceIte]
  exact hk b hv hb h1 h2

/-! ### Pool steps -/

theorem post_create (hf : FInv base A st) (hh : HInv st) (hp : (A.ty p).isPool = false) :
    Post base A ((A.kill p).set p .own) st
      (.ok { st.setV p (.pool st.np) with pl := upd st.pl st.np ⟨true, 0⟩, np := st.np + 1 }) := by
  have hnp : ∀ j, j < st.np → upd st.pl st.np ⟨true, 0⟩ j = st.pl j := by
    intro j hj; have : j ≠ st.np := by omega
    simp [upd, this]
  let st1 : St := { st with pl := upd st.pl st.np ⟨true, 0⟩, np := st.np + 1 }
  have e1 : Ext st.np st st1 := ⟨hnp, Nat.le_refl _, Nat.le_succ _, fun _ _ => ⟨rfl, rfl⟩⟩
  have f1 : FInv base (A.kill p) st1 := finv_kill (finv_heap hf rfl e1)
  have hkp : ((A.kill p).ty p).isPool = false := by
    rcases kill_ty A p p with e | e <;> rw [e]
    · exact hp
    · rfl
  have hh1 : HInv st1 :=
    { stat := by rw [show st1.pl 0 = st.pl 0 from hnp 0 hh.np1]; exact hh.stat
      np1 := Nat.le_succ_of_le hh.np1
      fld := hh.fld
      cnt := hh.cnt
      gl := fun g => ptrOk_mono (hh.gl g) (hnp 0 hh.np1) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
      sf := fun z s => ptrOk_mono (hh.sf z s) (hnp 0 hh.np1) (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩) }
  -- The new owner: pool `st.np`, held by no other owner.
  have fresh : ∀ z, (A.kill p).ty z = .own → st1.ρ z ≠ .pool st.np := by
    intro z hz hρ
    have hz' : A.ty z = .own := by rcases kill_ty A p z with e | e <;> rw [e] at hz <;> first | exact hz | cases hz
    obtain ⟨j, h1, _, _, h4⟩ := hf.own z hz'
    rw [show st1.ρ z = st.ρ z from rfl, h1] at hρ; injection hρ with hρ; omega
  have hlive : (st1.pl st.np).live = true := by simp [st1, upd]
  have f2 : FInv base ((A.kill p).set p .own) (st1.setV p (.pool st.np)) :=
    { base1 := f1.base1
      baseNp := f1.baseNp
      own := fun z hz => by
        by_cases e : z = p
        · subst e; exact ⟨st.np, by simp [St.setV, upd], hlive, hf.baseNp, Nat.lt_succ_self _⟩
        · simp [Ctx.set, upd, e] at hz; simpa [St.setV, upd, e] using f1.own z hz
      ownU := fun z y hz hy hzy => by
        by_cases e : z = p <;> by_cases e' : y = p
        · rw [e, e']
        · subst e; simp [Ctx.set, upd, e'] at hy
          simp [St.setV, upd, e'] at hzy; exact absurd hzy.symm (fresh y hy)
        · subst e'; simp [Ctx.set, upd, e] at hz
          simp [St.setV, upd, e] at hzy; exact absurd hzy (fresh z hz)
        · simp [Ctx.set, upd, e, e'] at hz hy
          exact f1.ownU z y hz hy (by simpa [St.setV, upd, e, e'] using hzy)
      bor := fun z hz => by
        have e : z ≠ p := by rintro rfl; simp [Ctx.set, upd] at hz
        simp [Ctx.set, upd, e] at hz; simpa [St.setV, upd, e] using f1.bor z hz
      val := fun z hz => by
        have e : z ≠ p := by rintro rfl; simp [Ctx.set, upd, Ty.isPool] at hz
        have h1 : ((A.kill p).set p .own).ty z = (A.kill p).ty z := by simp [Ctx.set, upd, e]
        have h2 : (st1.setV p (.pool st.np)).ρ z = st1.ρ z := by simp [St.setV, upd, e]
        rw [h1] at hz; rw [h1, h2]; exact tyOk_set hkp (f1.val z hz) }
  refine ⟨f2, ⟨hh1.stat, hh1.np1, hh1.fld, hh1.cnt, hh1.gl, hh1.sf⟩, ⟨fun j hj => hnp j (Nat.lt_of_lt_of_le hj hf.baseNp), Nat.le_refl _, Nat.le_succ _,
    fun _ _ => ⟨rfl, rfl⟩⟩, fun z hz => ?_⟩
  have e : z ≠ p := by rintro rfl; rw [hz] at hp; cases hp
  simp [St.setV, upd, e]

theorem post_destroy (hf : FInv base A st) (hh : HInv st) (hp : A.ty p = .own) (hρ : st.ρ p = .pool i) :
    Post base A ((A.kill p).set p .none) st (.ok { st with pl := upd st.pl i ⟨false, (st.pl i).epoch⟩ }) := by
  obtain ⟨j, hj, _, hbi, _⟩ := hf.own p hp
  rw [hρ] at hj; injection hj with hj; subst hj
  have hA' : ∀ z q, ((A.kill p).set p .none).ty z = .ptr (.pv q) → q ≠ p ∧ A.ty z = .ptr (.pv q) := by
    intro z q hz
    have ez : z ≠ p := by rintro rfl; simp [Ctx.set, upd] at hz
    simp [Ctx.set, upd, ez] at hz; exact kill_ptr A p z q hz
  refine ⟨finv_pl (finv_drop hf) hbi (fun z hz hz' => ?_) (no_ptr_into hf hp hρ hA'),
    hinv_pl hh (Nat.le_trans hf.base1 hbi), ext_pl hbi, fun _ _ => rfl⟩
  have ez : z ≠ p := by rintro rfl; simp [Ctx.set, upd] at hz
  simp [Ctx.set, upd, ez] at hz
  have hz2 : A.ty z = .own := by rcases kill_ty A p z with e | e <;> rw [e] at hz <;> first | exact hz | cases hz
  exact absurd (hf.ownU z p hz2 hp (by rw [hz', hρ])) ez

theorem post_reset (hf : FInv base A st) (hh : HInv st) (hp : A.ty p = .own) (hρ : st.ρ p = .pool i) :
    Post base A (A.kill p) st (.ok { st with pl := upd st.pl i ⟨true, (st.pl i).epoch + 1⟩ }) := by
  obtain ⟨j, hj, _, hbi, _⟩ := hf.own p hp
  rw [hρ] at hj; injection hj with hj; subst hj
  exact ⟨finv_pl (finv_kill hf) hbi (fun _ _ _ => rfl) (no_ptr_into hf hp hρ (kill_ptr A p)),
    hinv_pl hh (Nat.le_trans hf.base1 hbi), ext_pl hbi, fun _ _ => rfl⟩

/-! ### Calls -/

theorem chkFn_spec (h : chkFn Rules.full P fn = true) :
    (∀ k, k < fn.aps.length → fn.root k < fn.npool) ∧ (∀ i, fn.rty = .pool i → i < fn.npool) ∧
    ∃ Af, chk Rules.full P fn.ctx fn.body = some Af ∧ resOk fn.rty (Af.ty fn.res) = true := by
  simp only [chkFn, Bool.and_eq_true, List.all_eq_true, List.mem_range, decide_eq_true_eq] at h
  obtain ⟨⟨h1, h2⟩, h3⟩ := h
  refine ⟨h1, fun i hi => by rw [hi] at h2; simpa using h2, ?_⟩
  cases hc : chk Rules.full P fn.ctx fn.body with
  | none => rw [hc] at h3; cases h3
  | some Af => rw [hc] at h3; exact ⟨Af, rfl, by simpa [Rules.full] using h3⟩

theorem rootF_pool (fn : Fn) (n : Nat) (h : a < fn.npool) : fn.rootF n a = a := by
  cases n <;> simp [Fn.rootF, h]

theorem argOk_full (h : argOk Rules.full T q = true) : T = .ptr (.pv q) := by
  cases T <;> simp [argOk] at h
  rename_i t; cases t <;> simp_all [Rules.full]

theorem sameOk_full (h : sameOk Rules.full T T' = true) : T = T' := by
  cases T <;> cases T' <;> simp_all [sameOk, Rules.full]

/-- The argument for a pointer parameter is tagged with the pool passed for the pool parameter its
chain of `_In_pool_of` names ends at: each link is checked against the argument it names. -/
theorem arg_root (hx : ∀ k, k < fn.aps.length → A.ptrArgOk Rules.full fn qs xs k = true) :
    ∀ n k, k < fn.aps.length → fn.rootF n (fn.aps.getD k 0) < fn.npool →
      A.ty (xs.getD k 0) = .ptr (.pv (qs.getD (fn.rootF n (fn.aps.getD k 0)) 0)) := by
  intro n
  induction n with
  | zero =>
    intro k hk hr
    have h := hx k hk
    simp only [Fn.rootF] at hr ⊢
    simp only [Ctx.ptrArgOk, hr, ↓reduceIte] at h
    exact argOk_full h
  | succ n ih =>
    intro k hk hr
    have h := hx k hk
    by_cases ha : fn.aps.getD k 0 < fn.npool
    · rw [rootF_pool fn _ ha] at hr ⊢
      simp only [Ctx.ptrArgOk, ha, ↓reduceIte] at h
      exact argOk_full h
    · by_cases hj : fn.aps.getD k 0 - fn.npool < fn.aps.length
      · simp only [Fn.rootF, ha, hj, ↓reduceIte] at hr ⊢
        simp only [Ctx.ptrArgOk, ha, ↓reduceIte] at h
        rw [sameOk_full h]
        exact ih _ hj hr
      · simp only [Fn.rootF, ha, hj, ↓reduceIte] at hr

theorem arg_root_full (hx : ∀ k, k < fn.aps.length → A.ptrArgOk Rules.full fn qs xs k = true)
    (k : Nat) (hk : k < fn.aps.length) (hr : fn.root k < fn.npool) :
    A.ty (xs.getD k 0) = .ptr (.pv (qs.getD (fn.root k) 0)) :=
  arg_root hx _ k hk hr

theorem finv_entry (hf : FInv base A st) (hh : HInv st) (hargs : A.argsOk Rules.full fn qs xs = true)
    (haps : ∀ k, k < fn.aps.length → fn.root k < fn.npool) :
    FInv st.np fn.ctx { st with ρ := entry fn st.ρ qs xs } := by
  simp only [Ctx.argsOk, Bool.and_eq_true, List.all_eq_true, List.mem_range] at hargs
  obtain ⟨hq, hx⟩ := hargs
  have notOwn : ∀ v, fn.ctx.ty v ≠ .own := by
    intro v hv; simp only [Fn.ctx] at hv; split at hv
    · cases hv
    · split at hv <;> cases hv
  exact {
    base1 := hh.np1
    baseNp := Nat.le_refl _
    own := fun v hv => absurd hv (notOwn v)
    ownU := fun v _ hv => absurd hv (notOwn v)
    bor := fun v hv => by
      by_cases h1 : v < fn.npool
      · obtain ⟨i, e1, e2, e3⟩ := pool_of hf (hq v h1)
        exact ⟨i, by simp only [entry, h1, ↓reduceIte]; exact e1, e2, e3⟩
      · simp only [Fn.ctx, h1, ↓reduceIte] at hv; split at hv <;> cases hv
    val := fun v hv => by
      by_cases h1 : v < fn.npool
      · simp [Fn.ctx, h1, Ty.isPool] at hv
      by_cases h2 : v < fn.npool + fn.aps.length
      · have hk : v - fn.npool < fn.aps.length := by omega
        have hct : fn.ctx.ty v = .ptr (.pv (fn.root (v - fn.npool))) := by simp [Fn.ctx, h1, h2]
        rw [hct]
        have ha := haps _ hk
        refine ⟨by simp only [Fn.ctx, ha, ↓reduceIte]; rfl, fun i hi => ?_⟩
        simp only [entry, ha, ↓reduceIte] at hi
        have hev : entry fn st.ρ qs xs v = st.ρ (xs.getD (v - fn.npool) 0) := by simp [entry, h1, h2]
        simp only [hev]
        have hA := arg_root_full hx _ hk ha
        have hval := hf.val _ (by rw [hA]; rfl)
        rw [hA] at hval
        exact hval.2 i hi
      · rw [show fn.ctx.ty v = .none by simp [Fn.ctx, h1, h2]]; trivial }

theorem post_ret (hf : FInv base A st) (hy : (A.ty y).isPool = false)
    (hargs : A.argsOk Rules.full fn qs xs = true)
    (hrty : ∀ i, fn.rty = .pool i → i < fn.npool) (hres : resOk fn.rty (Af.ty fn.res) = true)
    (hpost : Post st.np fn.ctx Af { st with ρ := entry fn st.ρ qs xs } (.ok st')) :
    Post base A (A.set y (resTy fn.rty qs)) st (.ok { st' with ρ := upd st.ρ y (st'.ρ fn.res) }) := by
  obtain ⟨f', h', e', b'⟩ := hpost
  let st1 : St := { st' with ρ := st.ρ }
  have e1 : Ext st.np st st1 := ⟨e'.pl, e'.nb, e'.np, e'.bk⟩
  have h1 : HInv st1 := ⟨h'.stat, h'.np1, h'.fld, h'.cnt, h'.gl, h'.sf⟩
  have f1 : FInv base A st1 := finv_heap hf rfl e1
  simp only [Ctx.argsOk, Bool.and_eq_true, List.all_eq_true, List.mem_range] at hargs
  have hv : TyOk A st1 (resTy fn.rty qs) (st'.ρ fn.res) := by
    have hval := f'.val fn.res
    generalize hT : Af.ty fn.res = T at hres hval
    cases hr : fn.rty with
    | void => trivial
    | int =>
      rw [hr] at hres; cases T <;> simp [resOk] at hres
      exact hval rfl
    | stat =>
      rw [hr] at hres; cases T <;> simp [resOk] at hres
      rename_i t; cases t <;> simp at hres
      exact hval rfl
    | pool i =>
      rw [hr] at hres; cases T <;> simp [resOk] at hres
      rename_i t; cases t <;> simp at hres
      subst hres
      rename_i p
      have hi := hrty p hr
      obtain ⟨_, hpv⟩ := hval rfl
      refine ⟨hargs.1 p hi, fun j hj => hpv j ?_⟩
      rw [b' p (by simp [Fn.ctx, hi])]
      simp only [entry, hi, ↓reduceIte]; exact hj
  have hT : (resTy fn.rty qs).isPool = false := by cases fn.rty <;> rfl
  exact post_trans ⟨f1, h1, e1.mono hf.baseNp, fun _ _ => rfl⟩ (post_setV f1 h1 hy hT hv)


theorem chk_store (h : chk Rules.full P A (.store x f y) = some A') :
    A' = A ∧ f ≠ 0 ∧ ∃ t, A.ty x = .ptr t ∧ (A.ty y = .int ∨ A.ty y = .ptr t) := by
  simp only [chk] at h
  generalize hT : A.ty x = T at h
  generalize hTy : A.ty y = T' at h
  cases T <;> simp at h
  rename_i t
  cases T' <;> simp [Rules.full] at h
  all_goals exact ⟨by simp_all, by simp_all, t, rfl, by simp_all⟩

/-! ## H4 on C types

A field H4 accepts lays out into number, `_In_pool` and `_Static` slots only,
at every depth, so a pool block never gets an owning field (the commands
`need_scalarFields` in PoolHoles.lean needs). A numbers-only struct lays out into
number slots only, so it may be nested in a pool struct. -/

mutual
theorem CTy.poolOk_slots : ∀ (t : CTy), t.poolOk = true → Slot.owned ∉ t.slots
  | .num, _ => by simp [CTy.slots]
  | .arr e n, h => by
    simp only [CTy.poolOk] at h
    simp only [CTy.slots, List.mem_flatten, List.mem_replicate, not_exists, not_and]
    intro l hl; rw [hl.2]; exact e.poolOk_slots h
  | .strct fs, h => by simp only [CTy.poolOk] at h; simp only [CTy.slots]; exact poolOkL_slots fs h
  | .inPool, _ => by simp [CTy.slots]
  | .stat, _ => by simp [CTy.slots]
  | .owned, h => by simp [CTy.poolOk] at h
theorem poolOkL_slots : ∀ (fs : List CTy), poolOkL fs = true → Slot.owned ∉ slotsL fs
  | [], _ => by simp [slotsL]
  | f :: fs, h => by
    simp only [poolOkL, Bool.and_eq_true] at h
    simp only [slotsL, List.mem_append, not_or]
    exact ⟨f.poolOk_slots h.1, poolOkL_slots fs h.2⟩
end

mutual
theorem CTy.numbersOnly_slots : ∀ (t : CTy), t.numbersOnly = true → ∀ s ∈ t.slots, s = .num
  | .num, _ => by simp [CTy.slots]
  | .arr e n, h => by
    simp only [CTy.numbersOnly] at h
    simp only [CTy.slots, List.mem_flatten, List.mem_replicate]
    rintro s ⟨l, ⟨_, rfl⟩, hs⟩; exact e.numbersOnly_slots h s hs
  | .strct fs, h => by simp only [CTy.numbersOnly] at h; simp only [CTy.slots]; exact numbersOnlyL_slots fs h
  | .inPool, h | .stat, h | .owned, h => by simp [CTy.numbersOnly] at h
theorem numbersOnlyL_slots : ∀ (fs : List CTy), numbersOnlyL fs = true → ∀ s ∈ slotsL fs, s = .num
  | [], _ => by simp [slotsL]
  | f :: fs, h => by
    simp only [numbersOnlyL, Bool.and_eq_true] at h
    simp only [slotsL, List.mem_append]
    rintro s (hs | hs)
    · exact f.numbersOnly_slots h.1 s hs
    · exact numbersOnlyL_slots fs h.2 s hs
end

mutual
theorem CTy.numbersOnly_poolOk : ∀ (t : CTy), t.numbersOnly = true → t.poolOk = true
  | .num, _ => rfl
  | .arr e _, h => by simp only [CTy.numbersOnly] at h; simp only [CTy.poolOk]; exact e.numbersOnly_poolOk h
  | .strct fs, h => by simp only [CTy.numbersOnly] at h; simp only [CTy.poolOk]; exact numbersOnlyL_poolOk fs h
  | .inPool, h | .stat, h | .owned, h => by simp [CTy.numbersOnly] at h
theorem numbersOnlyL_poolOk : ∀ (fs : List CTy), numbersOnlyL fs = true → poolOkL fs = true
  | [], _ => rfl
  | f :: fs, h => by
    simp only [numbersOnlyL, Bool.and_eq_true] at h
    simp only [poolOkL, f.numbersOnly_poolOk h.1, numbersOnlyL_poolOk fs h.2, Bool.and_self]
end

/-- Every slot of a numbers-only view is a number, so reading one through a cast yields a number. -/
theorem numbersOnly_getD (h : CTy.numbersOnly vt = true) (f : Nat) : vt.slots.getD f .num = .num := by
  rw [List.getD_eq_getElem?_getD]
  cases hs : vt.slots[f]? with
  | none => rfl
  | some s => exact vt.numbersOnly_slots h s (List.mem_of_getElem? hs)

/-! ### The main lemma -/

theorem exec_sound (hP : ∀ fn ∈ P, chkFn Rules.full P fn = true) :
    ∀ n st s A A' base, chk Rules.full P A s = some A' → FInv base A st → HInv st →
      Post base A A' st (exec P n st s) := by
  intro n
  induction n with
  | zero => intros; exact trivial
  | succ n ih =>
    intro st s A A' base hc hf hh
    cases s with
    | skip =>
      simp only [chk, Option.some.injEq] at hc; subst hc
      exact ⟨hf, hh, Ext.refl, fun _ _ => rfl⟩
    | seq a b =>
      simp only [chk] at hc
      cases ha : chk Rules.full P A a with
      | none => simp [ha] at hc
      | some A1 =>
        simp only [ha, Option.bind_some] at hc
        exact post_then (ih st a A A1 base ha hf hh) (chk_bor a A A1 ha)
          (fun st1 f1 h1 => ih st1 b A1 A' base hc f1 h1)
    | branch c a b =>
      simp only [chk] at hc
      cases ha : chk Rules.full P A a with
      | none => simp [ha] at hc
      | some A1 =>
        cases hb : chk Rules.full P A b with
        | none => simp [ha, hb] at hc
        | some A2 =>
          simp [ha, hb] at hc; subst hc
          cases c
          · exact post_weaken (ih st b A A2 base hb hf hh) (fun _ h => finv_join_r h)
          · exact post_weaken (ih st a A A1 base ha hf hh) (fun _ h => finv_join_l h)
    | create p =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hp
        simp only [Option.some.injEq] at hc; subst hc
        exact post_create hf hh (by simpa using hp)
    | destroy p =>
      simp only [chk] at hc
      split at hc
      · rename_i hm
        simp only [Option.some.injEq] at hc; subst hc
        have hp : A.ty p = .own := by simpa [Ctx.mayEnd, Rules.full] using hm
        obtain ⟨i, hρ, hl, _, _⟩ := hf.own p hp
        simp only [exec, hρ, hl, ↓reduceIte]
        simpa [Ctx.endP, Rules.full] using post_destroy hf hh hp hρ
      · cases hc
    | reset p =>
      simp only [chk] at hc
      split at hc
      · rename_i hm
        simp only [Option.some.injEq] at hc; subst hc
        have hp : A.ty p = .own := by simpa [Ctx.mayEnd, Rules.full] using hm
        obtain ⟨i, hρ, hl, _, _⟩ := hf.own p hp
        simp only [exec, hρ, hl, ↓reduceIte]
        simpa [Ctx.endP, Rules.full] using post_reset hf hh hp hρ
      · cases hc
    | alloc x t m =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hcond
        simp only [Option.some.injEq] at hc; subst hc
        simp only [Bool.or_eq_true, Bool.not_eq_true', not_or, Bool.not_eq_true] at hcond
        obtain ⟨hx, ht⟩ := hcond
        -- the tag's pool is live
        obtain ⟨i, hpo, hl, hty⟩ : ∃ i, poolOf st t = some i ∧ (st.pl i).live = true ∧
            ∀ st1 : St, st1.ρ = st.ρ → PtrOk st1 i (.ptr st.nb) → TyOk A st1 (.ptr t) (.ptr st.nb) := by
          cases t with
          | stat => exact ⟨0, rfl, by rw [hh.stat], fun _ _ h => h⟩
          | pv p =>
            have hp : (A.ty p).isPool = true := by simpa [Ctx.tagOk] using ht
            obtain ⟨i, hi, hl, _⟩ := pool_of hf hp
            refine ⟨i, by simp [poolOf, hi], hl, fun st1 hρ h => ⟨hp, fun j hj => ?_⟩⟩
            rw [hρ, hi] at hj; injection hj with hj; subst hj; exact h
        simp only [exec, hpo, hl, ↓reduceIte]
        have e1 : Ext st.np st (st.newBlk i m) := ext_newBlk
        have f1 := finv_heap (st' := st.newBlk i m) hf rfl e1
        have hok : PtrOk (st.newBlk i m) i (.ptr st.nb) :=
          Or.inr (Or.inr ⟨st.nb, rfl, Nat.lt_succ_self _, by simp [St.newBlk, upd], by simp [St.newBlk, upd]⟩)
        exact post_trans (post_heap hf e1 rfl (hinv_newBlk hh))
          (post_setV f1 (hinv_newBlk hh) (by simpa using hx) rfl (hty _ rfl hok))
    | const x m =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hx
        simp only [Option.some.injEq] at hc; subst hc
        exact post_setV hf hh (by simpa using hx) rfl ⟨m, rfl⟩
    | copy y x =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hy
        have hy' : (A.ty y).isPool = false := by simpa using hy
        generalize hT : A.ty x = T at hc
        have hv := hf.val x
        rw [hT] at hv
        cases T <;> simp [Rules.full] at hc <;> subst hc
        · exact post_setV hf hh hy' rfl (hv rfl)
        · exact post_setV hf hh hy' rfl (hv rfl)
    | load y x f =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hy
        have hy' : (A.ty y).isPool = false := by simpa using hy
        generalize hT : A.ty x = T at hc
        cases T <;> simp at hc
        subst hc
        rename_i t
        exact post_withBlk hf hh hT (fun b _ hb to _ => post_setV hf hh hy' rfl (to _ (hh.fld b hb f)))
    | store x f y =>
      obtain ⟨hAA, hf0, t, hT, hy⟩ := chk_store hc
      rw [hAA]
      have hfld : ∀ b, (∀ v, TyOk A st (.ptr t) v → FldOk st b v) → FldOk st b (st.ρ y) := by
        intro b fr
        have hv := hf.val y
        rcases hy with hy | hy <;> rw [hy] at hv
        · obtain ⟨n, hn⟩ := hv rfl; exact Or.inr (Or.inl ⟨n, hn⟩)
        · exact fr _ (hv rfl)
      exact post_withBlk hf hh hT (fun b _ hb _ fr =>
        post_heap hf ext_setF rfl (hinv_setF hh hb (hfld b fr) (fun h => absurd h hf0)))
    | idx x i =>
      simp only [chk] at hc
      generalize hT : A.ty x = T at hc
      cases T <;> simp at hc
      subst hc
      refine post_withBlk hf hh hT (fun b _ hb _ _ => ?_)
      obtain ⟨c, hc, hcl⟩ := hh.cnt b hb
      simp only [hc]
      split
      · rename_i hic; simp only [show i < (st.bk b).len by omega, ↓reduceIte]; exact ⟨hf, hh, Ext.refl, fun _ _ => rfl⟩
      · trivial
    | shrink x k =>
      simp only [chk] at hc
      generalize hT : A.ty x = T at hc
      cases T <;> simp at hc
      subst hc
      refine post_withBlk hf hh hT (fun b _ hb _ _ => ?_)
      obtain ⟨c, hc, hcl⟩ := hh.cnt b hb
      simp only [hc]
      split
      · rename_i hk
        exact post_heap hf ext_setF rfl
          (hinv_setF hh hb (Or.inr (Or.inl ⟨k, rfl⟩)) (fun _ => ⟨k, rfl, Nat.le_trans hk hcl⟩))
      · trivial
    | gstore g x =>
      simp only [chk] at hc
      have hv := hf.val x
      have hx : PtrOk st 0 (st.ρ x) ∧ A' = A := by
        generalize hT : A.ty x = T at hc hv
        cases T <;> simp [Rules.full] at hc
        · obtain ⟨n, hn⟩ := hv rfl; exact ⟨Or.inr (Or.inl ⟨n, hn⟩), hc.symm⟩
        · rename_i t; cases t <;> simp at hc
          exact ⟨hv rfl, hc.symm⟩
      obtain ⟨hx, rfl⟩ := hx
      refine post_heap hf (Ext.of_eq rfl rfl rfl rfl) rfl
        { stat := hh.stat, np1 := hh.np1, fld := hh.fld, cnt := hh.cnt, gl := fun g' => ?_, sf := hh.sf }
      by_cases e : g' = g
      · subst e; have : upd st.gl g' (st.ρ x) g' = st.ρ x := by simp [upd]
        show PtrOk _ 0 (upd st.gl g' (st.ρ x) g'); rw [this]
        exact ptrOk_mono hx rfl (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
      · have : upd st.gl g (st.ρ x) g' = st.gl g' := by simp [upd, e]
        show PtrOk _ 0 (upd st.gl g (st.ρ x) g'); rw [this]
        exact ptrOk_mono (hh.gl g') rfl (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
    | gload y g =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hy
        simp only [Option.some.injEq] at hc; subst hc
        exact post_setV hf hh (by simpa using hy) rfl (hh.gl g)
    | sload y x s =>
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hy
        have hy' : (A.ty y).isPool = false := by simpa using hy
        generalize hT : A.ty x = T at hc
        cases T <;> simp at hc
        subst hc
        exact post_withBlk hf hh hT (fun b _ _ _ _ => post_setV hf hh hy' rfl (hh.sf b s))
    | sstore x s y =>
      -- A `_Static` field holds what a global may: the pointer must be `_Static` (pool 0).
      simp only [chk] at hc
      have hv := hf.val y
      have hx : (∃ t, A.ty x = .ptr t) ∧ PtrOk st 0 (st.ρ y) ∧ A' = A := by
        generalize hT : A.ty x = T at hc
        generalize hTy : A.ty y = T' at hc hv
        cases T <;> simp at hc
        rename_i t
        cases T' <;> simp [Rules.full] at hc
        · obtain ⟨n, hn⟩ := hv rfl; exact ⟨⟨t, rfl⟩, Or.inr (Or.inl ⟨n, hn⟩), hc.symm⟩
        · rename_i t'; cases t' <;> simp at hc
          exact ⟨⟨t, rfl⟩, hv rfl, hc.symm⟩
      obtain ⟨⟨t, hT⟩, hy, rfl⟩ := hx
      refine post_withBlk hf hh hT (fun b _ _ _ _ => post_heap hf (Ext.of_eq rfl rfl rfl rfl) rfl
        { stat := hh.stat, np1 := hh.np1, fld := hh.fld, cnt := hh.cnt, gl := hh.gl, sf := fun b' s' => ?_ })
      show PtrOk _ 0 (upd st.sf b (upd (st.sf b) s (st.ρ y)) b' s')
      by_cases e : b' = b ∧ s' = s
      · obtain ⟨rfl, rfl⟩ := e
        simp only [upd, ↓reduceIte]
        exact ptrOk_mono hy rfl (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
      · have : upd st.sf b (upd (st.sf b) s (st.ρ y)) b' s' = st.sf b' s' := by
          by_cases eb : b' = b <;> simp_all [upd]
        rw [this]
        exact ptrOk_mono (hh.sf b' s') rfl (Nat.le_refl _) (fun _ _ => ⟨rfl, rfl⟩)
    | call y f qs xs =>
      simp only [chk] at hc
      cases hfn : P[f]? with
      | none => simp [hfn] at hc
      | some fn =>
        simp only [hfn] at hc
        split at hc
        · cases hc
        · rename_i hcond
          simp only [Option.some.injEq] at hc; subst hc
          simp only [Bool.or_eq_true, Bool.not_eq_true', not_or, Bool.not_eq_true] at hcond
          obtain ⟨hy, hargs⟩ := hcond
          have hy : (A.ty y).isPool = false := by simpa using hy
          have hargs : A.argsOk Rules.full fn qs xs = true := by simpa using hargs
          obtain ⟨haps, hrty, Af, hcf, hres⟩ := chkFn_spec (hP fn (List.mem_of_getElem? hfn))
          have hpost := ih { st with ρ := entry fn st.ρ qs xs } fn.body fn.ctx Af st.np hcf
            (finv_entry hf hh hargs haps) ⟨hh.stat, hh.np1, hh.fld, hh.cnt, hh.gl, hh.sf⟩
          simp only [exec, hfn]
          revert hpost
          generalize exec P n { st with ρ := entry fn st.ρ qs xs } fn.body = o
          intro hpost
          cases o with
          | ok st' => exact post_ret hf hy hargs hrty hres hpost
          | ub _ => exact hpost.elim
          | trap => trivial
          | outOfFuel => trivial
    | newObj x f => simp [chk, Rules.full] at hc
    | freeObj x f => simp [chk, Rules.full] at hc
    | readObj x f => simp [chk, Rules.full] at hc
    | view y x vt =>
      -- A view is a copy of the pointer with the source's tag: it borrows from the same pool.
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hy
        have hy' : (A.ty y).isPool = false := by simp_all
        generalize hT : A.ty x = T at hc
        have hv := hf.val x
        rw [hT] at hv
        cases T <;> simp [Rules.full] at hc
        subst hc
        exact post_setV hf hh hy' rfl (hv rfl)
    | vload y x vt f =>
      -- Under the full rules the view is numbers only, so what is read is a number.
      simp only [chk] at hc
      split at hc
      · cases hc
      · rename_i hcond
        have hy' : (A.ty y).isPool = false := by simp_all
        have hn : vt.numbersOnly = true := by simp_all [Rules.full]
        have hg := numbersOnly_getD hn f
        generalize hT : A.ty x = T at hc
        cases T <;> simp only [hg, reduceCtorEq, Option.some.injEq] at hc
        subst hc
        refine post_withBlk hf hh hT (fun b _ _ _ _ => ?_)
        simp only [hg, ofBytes, beq_self_eq_true, ↓reduceIte]
        exact post_setV hf hh hy' rfl ⟨_, rfl⟩
    | free x =>
      -- Only an owner is freed, and an owner is a pool handle, which `free` does not take.
      simp only [chk] at hc
      split at hc
      · rename_i ho
        obtain ⟨i, hρ, _⟩ := hf.own x (by simpa using ho)
        simp only [exec, hρ]
        trivial
      · cases hc

/-! ## The theorem -/

theorem finv_init : FInv 1 Ctx.init St.init where
  base1 := Nat.le_refl _
  baseNp := Nat.le_refl _
  own _ h := by cases h
  ownU _ _ h := by cases h
  bor _ h := by cases h
  val _ _ := trivial

theorem hinv_init : HInv St.init where
  stat := rfl
  np1 := Nat.le_refl _
  fld _ h := absurd h (Nat.not_lt_zero _)
  cnt _ h := absurd h (Nat.not_lt_zero _)
  gl _ := Or.inl rfl
  sf _ _ := Or.inl rfl

/-- **Soundness.** A program the checker accepts under H1-H5 never reaches
UB for any fuel: no load or store through a pointer into a dead or reset
pool, no freed object read through a pool block, no index past a buffer,
no use of a dead pool. Arguments may alias freely. -/
theorem pool_sound (h : checkProg Rules.full P main = true) (n : Nat) (k : UB) :
    exec P n St.init main ≠ .ub k := by
  simp only [checkProg, Bool.and_eq_true, List.all_eq_true, Option.isSome_iff_exists] at h
  obtain ⟨hP, A', hc⟩ := h
  intro he
  have := exec_sound hP n St.init main Ctx.init A' 1 hc finv_init hinv_init
  rw [he] at this; exact this

theorem pool_no_dangling (h : checkProg Rules.full P main = true) (n : Nat) :
    exec P n St.init main ≠ .ub .dangling ∧ exec P n St.init main ≠ .ub .objFreed :=
  ⟨pool_sound h n _, pool_sound h n _⟩

/-! ## H4: no exclusivity between pointers of one pool

A helper with `m` pointer parameters, all `_In_pool_of(p)`, whose body is
any sequence of stores `a->f = b`, loads `a = b->f` and byte views
`a = (T *)b` of a numbers-only `T` among them, is accepted, and so is a
caller that passes the same pointer for every parameter. By `pool_sound` no
interleaving of them, under any aliasing, reaches UB. -/

inductive AOp where
  /-- `a->(f+1) = b` (field 0, the count, is not stored to). -/
  | st (a f b : Nat)
  /-- `a = b->f` -/
  | ld (a b f : Nat)
  /-- `a = (T *)b` for a numbers-only struct `T` (`vt`). -/
  | vw (a b : Nat) (vt : CTy)

def AOp.stmt : AOp → Stmt
  | .st a f b => .store (1 + a) (f + 1) (1 + b)
  | .ld a b f => .load (1 + a) (1 + b) f
  | .vw a b vt => .view (1 + a) (1 + b) vt

def AOp.ok (m : Nat) : AOp → Prop
  | .st a _ b => a < m ∧ b < m
  | .ld a b _ => a < m ∧ b < m
  | .vw a b vt => a < m ∧ b < m ∧ vt.numbersOnly = true

/-- A helper whose pointer parameters are tagged by `aps`, each chain ending at its one pool
parameter. -/
def aliasFnOf (aps : List Nat) (ops : List AOp) : Fn :=
  ⟨1, aps, ops.foldr (fun op s => .seq op.stmt s) .skip, 0, .void⟩

/-- Every pointer parameter `_In_pool_of(p)`. -/
def aliasFn (m : Nat) (ops : List AOp) : Fn := aliasFnOf (List.replicate m 0) ops

/-- Pointer parameter 0 `_In_pool_of(p)`, and `m` more `_In_pool_of` that block. -/
def aliasSameFn (m : Nat) (ops : List AOp) : Fn := aliasFnOf (0 :: List.replicate m 1) ops

/-- `p = pool_create(); x = pool_alloc(p); h(p, x, x, ..., x);` -/
def aliasMain (m : Nat) : Stmt :=
  .seq (.create 0) (.seq (.alloc 1 (.pv 0) 0) (.call 2 0 [0] (List.replicate m 1)))

theorem getD_lt (l : List Nat) (h : k < l.length) : l.getD k d = l[k] := by
  simp [List.getD_eq_getElem?_getD, h]

/-- Each chain of tags ends at pool parameter 0 through pointer parameters. -/
def RootsAt0 (aps : List Nat) : Prop :=
  ∀ ops a, a < aps.length → (aliasFnOf aps ops).root a = 0

theorem alias_ty (aps : List Nat) (a : Nat) (ops : List AOp) (hr : RootsAt0 aps) (h : a < aps.length) :
    (aliasFnOf aps ops).ctx.ty (1 + a) = .ptr (.pv 0) := by
  have h2 : 1 + a < 1 + aps.length := by omega
  have e := hr ops a h
  simp only [aliasFnOf] at e h2
  simp [Fn.ctx, aliasFnOf, h2, e]

theorem alias_op (aps : List Nat) (ops' : List AOp) (op : AOp) (hr : RootsAt0 aps) (h : op.ok aps.length) :
    chk Rules.full P (aliasFnOf aps ops').ctx op.stmt = some (aliasFnOf aps ops').ctx := by
  cases op with
  | st a f b =>
    obtain ⟨ha, hb⟩ := h
    simp [AOp.stmt, chk, alias_ty aps a ops' hr ha, alias_ty aps b ops' hr hb, Rules.full]
  | ld a b f =>
    obtain ⟨ha, hb⟩ := h
    have hset : (aliasFnOf aps ops').ctx.set (1 + a) (.ptr (.pv 0)) = (aliasFnOf aps ops').ctx := by
      simp only [Ctx.set]
      congr 1
      funext z
      simp only [upd]
      split
      · rename_i e; subst e; exact (alias_ty aps a ops' hr ha).symm
      · rfl
    simp [AOp.stmt, chk, alias_ty aps a ops' hr ha, alias_ty aps b ops' hr hb, Ty.isPool, hset]
  | vw a b vt =>
    obtain ⟨ha, hb, hn⟩ := h
    have hset : (aliasFnOf aps ops').ctx.set (1 + a) (.ptr (.pv 0)) = (aliasFnOf aps ops').ctx := by
      simp only [Ctx.set]
      congr 1
      funext z
      simp only [upd]
      split
      · rename_i e; subst e; exact (alias_ty aps a ops' hr ha).symm
      · rfl
    simp [AOp.stmt, chk, alias_ty aps a ops' hr ha, alias_ty aps b ops' hr hb, Ty.isPool, hset, hn, Rules.full]

theorem alias_body (aps : List Nat) (ops ops' : List AOp) (hr : RootsAt0 aps) (h : ∀ op ∈ ops, op.ok aps.length) :
    chk Rules.full P (aliasFnOf aps ops').ctx (ops.foldr (fun op s => .seq op.stmt s) .skip) =
      some (aliasFnOf aps ops').ctx := by
  induction ops with
  | nil => rfl
  | cons op ops ih =>
    have hrest := ih (fun o ho => h o (List.mem_cons_of_mem _ ho))
    rw [List.foldr_cons]
    simp only [chk, alias_op aps ops' op hr (h op List.mem_cons_self), Option.bind_some, hrest]

/-- Accepted with the same pointer for every parameter, if each tag names pool parameter 0 or a
pointer parameter. -/
theorem alias_accepted (aps : List Nat) (ops : List AOp) (hr : RootsAt0 aps)
    (hn : ∀ k, k < aps.length → aps.getD k 0 = 0 ∨ (1 ≤ aps.getD k 0 ∧ aps.getD k 0 - 1 < aps.length))
    (h : ∀ op ∈ ops, op.ok aps.length) :
    checkProg Rules.full [aliasFnOf aps ops] (aliasMain aps.length) = true := by
  have hfn : chkFn Rules.full [aliasFnOf aps ops] (aliasFnOf aps ops) = true := by
    have hb : chk Rules.full [aliasFnOf aps ops] (aliasFnOf aps ops).ctx (aliasFnOf aps ops).body =
        some (aliasFnOf aps ops).ctx := alias_body aps ops ops hr h
    unfold chkFn; rw [hb]
    simp only [Bool.and_eq_true, List.all_eq_true, List.mem_range, decide_eq_true_eq]
    refine ⟨⟨fun k hk => ?_, by simp [aliasFnOf]⟩, by simp [aliasFnOf, resOk]⟩
    rw [hr ops k (by simpa [aliasFnOf] using hk)]; simp [aliasFnOf]
  simp only [checkProg, List.all_cons, List.all_nil, hfn, Bool.true_and, Bool.and_true]
  simp only [aliasMain, chk, Option.bind, List.getElem?_cons_zero, aliasFnOf]
  simp [Ctx.init, Ctx.kill, Ctx.set, Ctx.tagOk, upd, Ty.isPool, Ctx.argsOk]
  intro k hk
  have hk' := hn k hk
  rw [getD_lt _ hk] at hk'
  rcases hk' with h0 | ⟨h1, h2⟩
  · simp [Ctx.ptrArgOk, List.getElem?_replicate, hk, h0, argOk, Rules.full, upd]
  · have : ¬ aps[k] < 1 := by omega
    simp [Ctx.ptrArgOk, List.getElem?_replicate, hk, this, sameOk, upd, h2, Rules.full]

theorem roots_replicate (m : Nat) : RootsAt0 (List.replicate m 0) := by
  intro ops a ha
  simp only [Fn.root, aliasFnOf]
  have e : (List.replicate m 0).getD a 0 = 0 := by
    simp at ha; simp [List.getD_eq_getElem?_getD, ha]
  rw [e]
  exact rootF_pool _ _ (by show 0 < 1; omega)

theorem roots_same (m : Nat) : RootsAt0 (0 :: List.replicate m 1) := by
  intro ops a ha
  simp only [Fn.root, aliasFnOf, List.length_cons]
  cases a with
  | zero => simp [Fn.rootF]
  | succ a =>
    have ha' : a < m := by simpa using ha
    simp [Fn.rootF, ha', rootF_pool]

theorem pool_alias_sound (m : Nat) (ops : List AOp) (h : ∀ op ∈ ops, op.ok m) (n : Nat) (k : UB) :
    exec [aliasFn m ops] n St.init (aliasMain m) ≠ .ub k := by
  have := alias_accepted (List.replicate m 0) ops (roots_replicate m)
    (fun k hk => Or.inl (by simp at hk; simp [List.getD_eq_getElem?_getD, hk])) (by simpa using h)
  simpa [aliasFn] using pool_sound this n k

/-- The same with no pool handle named: pointer parameter 0 is a block (in the model, of a pool
parameter the C code never names), and the other `m` are `_In_pool_of` it, as nginx's mp4 helpers
take `mp4` and blocks of its pool. Every argument is the same pointer. -/
theorem pool_alias_same_sound (m : Nat) (ops : List AOp) (h : ∀ op ∈ ops, op.ok (m + 1)) (n : Nat) (k : UB) :
    exec [aliasSameFn m ops] n St.init (aliasMain (m + 1)) ≠ .ub k := by
  have := alias_accepted (0 :: List.replicate m 1) ops (roots_same m)
    (fun k hk => by
      cases k with
      | zero => exact Or.inl rfl
      | succ k =>
        have hk' : k < m := by simpa using hk
        exact Or.inr (by simp [List.getD_eq_getElem?_getD, hk']))
    (by simpa using h)
  simpa [aliasSameFn] using pool_sound this n k

end SafeC.Pool
