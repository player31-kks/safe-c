-- std::pmr arenas: a container keeps the memory resource it was built with, so the checker tags each container
-- with that resource and refuses an arena's release() or end while a container tagged with it is live. A checked
-- program then never allocates, frees or reads through a released or destroyed arena, never swaps two containers
-- on different resources (`pmr_sound`), and hands the caller only containers on a resource that outlives it.
namespace SafeCxx.Pmr

/-- A container's memory resource: the default one, which lives as long as the program, or arena `a`. -/
inductive Res | dflt | arena (a : Nat)
  deriving DecidableEq

inductive ArenaSt | unbuilt | live | dead
  deriving DecidableEq

structure Cont where
  res : Res
  /-- Run time only: its arena was released or destroyed while it held memory there. The checker never reads
  it. -/
  stale : Bool := false

structure St where
  /-- Arena `a` is the caller's (a lifetime-annotated `memory_resource *` parameter): it outlives this
  function, which may not release or destroy it. -/
  outer : Nat → Bool
  arenas : Nat → ArenaSt
  conts : Nat → Option Cont
  /-- Every container ever built, so the checker can look at all of them. -/
  made : List Nat
  /-- Containers returned, or stored in the caller's objects. -/
  out : List Cont

def St.init (outer : Nat → Bool) : St :=
  { outer, arenas := fun a => if outer a then .live else .unbuilt, conts := fun _ => none, made := [], out := [] }

inductive Op
  | arena (a : Nat)          -- std::pmr::monotonic_buffer_resource a;
  | make (c : Nat) (r : Res) -- std::pmr::vector<int> c;  or  c(&a)
  | copy (c d : Nat)         -- auto d = c;  d is on the default resource
  | move (c d : Nat)         -- auto d = std::move(c);  d takes c's resource, and c keeps it
  | assign (c d : Nat)       -- d = c;  d = std::move(c);  d keeps its own resource
  | swap (c d : Nat)
  | use (c : Nat)            -- push_back, clear, a read: allocates, frees or reads through c's resource
  | drop (c : Nat)           -- c's destructor
  | release (a : Nat)        -- a.release()
  | kill (a : Nat)           -- a's destructor
  | ret (c : Nat)            -- return c, or store it in the caller's object

inductive UB | dangling | mix
inductive Out | ok (s : St) | ub (k : UB)

def upd {α} (f : Nat → α) (i : Nat) (v : α) : Nat → α := fun j => if j = i then v else f j

/-! ## Run time -/

def St.resLive (s : St) : Res → Bool
  | .dflt => true
  | .arena a => s.arenas a == .live

/-- Touching `c` would touch freed memory: it is gone, its arena was released under it, or its arena is gone. -/
def St.bad (s : St) (c : Nat) : Bool :=
  match s.conts c with
  | some k => k.stale || !s.resLive k.res
  | none => true

def mark (a : Nat) (k : Cont) : Cont := if k.res = .arena a then { k with stale := true } else k

def St.fault (s : St) : Op → Option UB
  | .copy c _ | .use c | .drop c => if s.bad c then some .dangling else none
  | .assign c d => if s.bad c || s.bad d then some .dangling else none
  | .move c _ | .ret c => if (s.conts c).isNone then some .dangling else none
  | .swap c d => match s.conts c, s.conts d with
    | some k, some l => if k.res = l.res then none else some .mix
    | _, _ => some .dangling
  | .release a | .kill a => if s.arenas a = .live then none else some .dangling
  | .arena _ | .make _ _ => none

def St.post (s : St) : Op → St
  | .arena a => { s with arenas := upd s.arenas a .live }
  | .make c r => { s with conts := upd s.conts c (some { res := r }), made := c :: s.made }
  | .copy _ d => { s with conts := upd s.conts d (some { res := .dflt }), made := d :: s.made }
  | .move c d => { s with conts := upd s.conts d (s.conts c), made := d :: s.made }
  | .assign _ _ | .use _ => s
  | .swap c d => { s with conts := upd (upd s.conts c (s.conts d)) d (s.conts c) }
  | .drop c => { s with conts := upd s.conts c none }
  | .release a => { s with conts := fun c => (s.conts c).map (mark a), out := s.out.map (mark a) }
  | .kill a =>
    { s with arenas := upd s.arenas a .dead, conts := fun c => (s.conts c).map (mark a), out := s.out.map (mark a) }
  | .ret c => { s with conts := upd s.conts c none, out := ((s.conts c).map (· :: s.out)).getD s.out }

/-- After the function: its own arenas are destroyed, then the caller uses what it was handed. -/
def St.finish (s : St) : Out :=
  if s.out.all (fun k => !k.stale && match k.res with | .dflt => true | .arena a => s.outer a && s.arenas a == .live)
  then .ok s else .ub .dangling

def exec : St → List Op → Out
  | s, [] => s.finish
  | s, op :: ops => match s.fault op with
    | some k => .ub k
    | none => exec (s.post op) ops

/-! ## The checker: reads each container's tag and each arena's state, never `stale` -/

def St.tag (s : St) (c : Nat) : Option Res := (s.conts c).map (·.res)

def St.guard (s : St) : Op → Bool
  | .arena a => s.arenas a == .unbuilt
  | .make c r => s.tag c == none && s.resLive r
  | .copy c d | .move c d => s.tag c != none && s.tag d == none
  | .assign c d => s.tag c != none && s.tag d != none
  | .swap c d => s.tag c != none && s.tag c == s.tag d
  | .use c | .drop c => s.tag c != none
  | .release a | .kill a => s.arenas a == .live && !s.outer a && s.made.all (fun c => s.tag c != some (.arena a))
  | .ret c => match s.tag c with
    | some .dflt => true
    | some (.arena a) => s.outer a
    | none => false

def check : St → List Op → Bool
  | _, [] => true
  | s, op :: ops => s.guard op && check (s.post op) ops

/-! ## Soundness -/

structure Inv (s : St) : Prop where
  conts : ∀ c k, s.conts c = some k → c ∈ s.made ∧ k.stale = false ∧ s.resLive k.res = true
  out : ∀ k ∈ s.out, k.stale = false ∧ (k.res = .dflt ∨ ∃ a, k.res = .arena a ∧ s.outer a = true)
  outer : ∀ a, s.outer a = true → s.arenas a = .live

theorem inv_init (outer : Nat → Bool) : Inv (St.init outer) :=
  ⟨by simp [St.init], by simp [St.init], fun a h => by
    have h' : outer a = true := h
    simp [St.init, h']⟩

theorem tag_some {s : St} {c : Nat} (h : s.tag c ≠ none) : ∃ k, s.conts c = some k := by
  unfold St.tag at h; cases e : s.conts c <;> simp_all

theorem bad_false {s : St} (hi : Inv s) {c : Nat} (h : s.tag c ≠ none) : s.bad c = false := by
  obtain ⟨k, hk⟩ := tag_some h
  obtain ⟨-, h1, h2⟩ := hi.conts c k hk
  simp [St.bad, hk, h1, h2]

theorem map_eq_self {α} {f : α → α} : ∀ {l : List α}, (∀ x ∈ l, f x = x) → l.map f = l
  | [], _ => rfl
  | x :: xs, h => by
    simp [h x List.mem_cons_self, map_eq_self (fun y hy => h y (List.mem_cons_of_mem _ hy))]

/-- No live container and nothing handed out is on arena `a`, so marking it changes nothing. -/
theorem mark_noop {s : St} (hi : Inv s) {a : Nat} (ho : s.outer a = false)
    (hm : s.made.all (fun c => s.tag c != some (.arena a)) = true) :
    (fun c => (s.conts c).map (mark a)) = s.conts ∧ s.out.map (mark a) = s.out ∧
      ∀ c k, s.conts c = some k → k.res ≠ .arena a := by
  have hc : ∀ c k, s.conts c = some k → k.res ≠ .arena a := by
    intro c k hk e
    have hmem := (hi.conts c k hk).1
    have := List.all_eq_true.mp hm c hmem
    simp [St.tag, hk, e] at this
  refine ⟨funext fun c => ?_, ?_, hc⟩
  · cases e : s.conts c with
    | none => rfl
    | some k => simp [mark, hc c k e]
  · apply map_eq_self
    intro k hk
    have hr : k.res ≠ .arena a := by
      rcases (hi.out k hk).2 with h | ⟨b, hb, hob⟩
      · simp [h]
      · rw [hb]; intro e; cases e; simp [hob] at ho
    simp [mark, hr]

theorem fault_none {s : St} (hi : Inv s) {op : Op} (hg : s.guard op = true) : s.fault op = none := by
  cases op with
  | arena | make => rfl
  | copy c d =>
    simp only [St.guard, Bool.and_eq_true, bne_iff_ne, ne_eq] at hg
    simp [St.fault, bad_false hi hg.1]
  | use c | drop c =>
    simp only [St.guard, bne_iff_ne, ne_eq] at hg
    simp [St.fault, bad_false hi hg]
  | assign c d =>
    simp only [St.guard, Bool.and_eq_true, bne_iff_ne, ne_eq] at hg
    simp [St.fault, bad_false hi hg.1, bad_false hi hg.2]
  | move c d =>
    simp only [St.guard, Bool.and_eq_true, bne_iff_ne, ne_eq] at hg
    obtain ⟨k, hk⟩ := tag_some hg.1; simp [St.fault, hk]
  | ret c =>
    simp only [St.guard] at hg
    have : s.tag c ≠ none := by intro e; rw [e] at hg; simp at hg
    obtain ⟨k, hk⟩ := tag_some this; simp [St.fault, hk]
  | swap c d =>
    simp only [St.guard, Bool.and_eq_true, bne_iff_ne, ne_eq, beq_iff_eq] at hg
    obtain ⟨k, hk⟩ := tag_some hg.1
    have hd : s.tag d ≠ none := hg.2 ▸ hg.1
    obtain ⟨l, hl⟩ := tag_some hd
    have := hg.2; simp [St.tag, hk, hl] at this
    simp [St.fault, hk, hl, this]
  | release a | kill a =>
    simp only [St.guard, Bool.and_eq_true, beq_iff_eq] at hg
    simp [St.fault, hg.1.1]

theorem post_inv {s : St} (hi : Inv s) {op : Op} (hg : s.guard op = true) : Inv (s.post op) := by
  cases op with
  | arena a =>
    refine ⟨fun c k hk => ?_, hi.out, fun b hb => ?_⟩
    · obtain ⟨h0, h1, h2⟩ := hi.conts c k hk
      refine ⟨h0, h1, ?_⟩
      cases e : k.res with
      | dflt => rfl
      | arena b =>
        rw [e] at h2; simp only [St.resLive, beq_iff_eq] at h2
        simp only [St.post, St.resLive, upd, beq_iff_eq]; by_cases hb : b = a <;> simp_all
    · simp only [St.post, upd]; split <;> simp_all [hi.outer b hb]
  | make c r =>
    simp only [St.guard, Bool.and_eq_true, beq_iff_eq] at hg
    refine ⟨fun j k hk => ?_, hi.out, hi.outer⟩
    simp only [St.post, upd] at hk ⊢
    split at hk
    · cases hk; simp_all [St.resLive]
    · obtain ⟨h0, h1, h2⟩ := hi.conts j k hk; exact ⟨List.mem_cons_of_mem _ h0, h1, h2⟩
  | copy c d =>
    refine ⟨fun j k hk => ?_, hi.out, hi.outer⟩
    simp only [St.post, upd] at hk ⊢
    split at hk
    · cases hk; simp_all [St.resLive]
    · obtain ⟨h0, h1, h2⟩ := hi.conts j k hk; exact ⟨List.mem_cons_of_mem _ h0, h1, h2⟩
  | move c d =>
    refine ⟨fun j k hk => ?_, hi.out, hi.outer⟩
    simp only [St.post, upd] at hk ⊢
    split at hk
    · subst_vars; obtain ⟨-, h1, h2⟩ := hi.conts c k hk; exact ⟨List.mem_cons_self, h1, h2⟩
    · obtain ⟨h0, h1, h2⟩ := hi.conts j k hk; exact ⟨List.mem_cons_of_mem _ h0, h1, h2⟩
  | assign | use => exact hi
  | swap c d =>
    simp only [St.guard, Bool.and_eq_true, bne_iff_ne, ne_eq, beq_iff_eq] at hg
    obtain ⟨kc, hkc⟩ := tag_some hg.1
    obtain ⟨kd, hkd⟩ := tag_some (hg.2 ▸ hg.1)
    have mc := (hi.conts c kc hkc).1
    have md := (hi.conts d kd hkd).1
    refine ⟨fun j k hk => ?_, hi.out, hi.outer⟩
    simp only [St.post, upd] at hk ⊢
    split at hk
    · subst_vars; exact ⟨md, (hi.conts c k hk).2⟩
    · split at hk
      · subst_vars; exact ⟨mc, (hi.conts d k hk).2⟩
      · exact hi.conts j k hk
  | drop c =>
    refine ⟨fun j k hk => ?_, hi.out, hi.outer⟩
    simp only [St.post, upd] at hk
    split at hk
    · cases hk
    · exact hi.conts j k hk
  | release a =>
    simp only [St.guard, Bool.and_eq_true, beq_iff_eq, Bool.not_eq_true'] at hg
    obtain ⟨hc, ho, -⟩ := mark_noop hi hg.1.2 hg.2
    simp only [St.post, hc, ho]; exact hi
  | kill a =>
    simp only [St.guard, Bool.and_eq_true, beq_iff_eq, Bool.not_eq_true'] at hg
    obtain ⟨hc, ho, hne⟩ := mark_noop hi hg.1.2 hg.2
    simp only [St.post, hc, ho]
    refine ⟨fun c k hk => ?_, hi.out, fun b hb => ?_⟩
    · obtain ⟨h0, h1, h2⟩ := hi.conts c k hk
      refine ⟨h0, h1, ?_⟩
      have hr := hne c k hk
      cases e : k.res with
      | dflt => rfl
      | arena b =>
        rw [e] at h2 hr
        have : b ≠ a := fun h => hr (h ▸ rfl)
        simpa [St.resLive, upd, this] using h2
    · have hb' : s.outer b = true := hb
      have : b ≠ a := by intro e; subst e; simp [hb'] at hg
      simp [upd, this, hi.outer b hb']
  | ret c =>
    simp only [St.guard] at hg
    have ht : s.tag c ≠ none := by intro e; rw [e] at hg; simp at hg
    obtain ⟨k, hk⟩ := tag_some ht
    refine ⟨fun j l hl => ?_, fun l hl => ?_, hi.outer⟩
    · simp only [St.post, upd] at hl
      split at hl
      · cases hl
      · exact hi.conts j l hl
    · simp only [St.post, hk, Option.map_some, Option.getD_some, List.mem_cons] at hl
      rcases hl with rfl | hl
      · refine ⟨(hi.conts c l hk).2.1, ?_⟩
        simp only [St.tag, hk, Option.map_some] at hg
        cases e : l.res with
        | dflt => simp
        | arena a => rw [e] at hg; exact Or.inr ⟨a, rfl, hg⟩
      · exact hi.out l hl

theorem finish_ok {s : St} (hi : Inv s) : s.finish = .ok s := by
  have : s.out.all (fun k => !k.stale && match k.res with
      | .dflt => true | .arena a => s.outer a && s.arenas a == .live) = true := by
    refine List.all_eq_true.mpr fun k hk => ?_
    obtain ⟨h1, h2⟩ := hi.out k hk
    rcases h2 with h | ⟨a, ha, hoa⟩
    · simp [h1, h]
    · simp [h1, ha, hoa, hi.outer a hoa]
  simp [St.finish, this]

/-- A checked program never touches a released or destroyed arena through a container, never swaps containers
on different resources, and hands its caller only containers whose resource outlives the function. -/
theorem pmr_sound {s : St} {P : List Op} (hi : Inv s) (h : check s P = true) (k : UB) : exec s P ≠ .ub k := by
  induction P generalizing s with
  | nil => simp [exec, finish_ok hi]
  | cons op ops ih =>
    simp only [check, Bool.and_eq_true] at h
    simp only [exec, fault_none hi h.1]
    exact ih (post_inv hi h.1) h.2

theorem pmr_init_sound (outer : Nat → Bool) {P : List Op} (h : check (St.init outer) P = true) (k : UB) :
    exec (St.init outer) P ≠ .ub k := pmr_sound (inv_init outer) h k

/-! ## The trap list: each refused program would touch a dead arena or swap across resources -/

def none' : Nat → Bool := fun _ => false
def A := Res.arena 0
def B := Res.arena 1

/-- Two containers on two arenas swapped. -/
def swapAcross : List Op := [.arena 0, .arena 1, .make 0 A, .make 1 B, .swap 0 1]
example : check (St.init none') swapAcross = false := by decide
example : exec (St.init none') swapAcross = .ub .mix := rfl

/-- The arena ends first (it was declared after the container's owner, or the container outlives its scope). -/
def arenaFirst : List Op := [.arena 0, .make 0 A, .kill 0, .use 0]
example : check (St.init none') arenaFirst = false := by decide
example : exec (St.init none') arenaFirst = .ub .dangling := rfl

/-- release() while a container still holds arena memory. -/
def releaseLive : List Op := [.arena 0, .make 0 A, .use 0, .release 0, .use 0]
example : check (St.init none') releaseLive = false := by decide
example : exec (St.init none') releaseLive = .ub .dangling := rfl

/-- A move keeps the arena, so returning the moved-to container is refused. -/
def moveEscape : List Op := [.arena 0, .make 0 A, .move 0 1, .ret 1]
example : check (St.init none') moveEscape = false := by decide
example : exec (St.init none') moveEscape = .ub .dangling := rfl

/-- A copy is on the default resource, so returning it is accepted. -/
def copyEscape : List Op := [.arena 0, .make 0 A, .use 0, .copy 0 1, .drop 0, .kill 0, .ret 1]
example : check (St.init none') copyEscape = true := by decide

/-- A container on the caller's arena may be returned; the caller's arena may not be released here. -/
def callerArena : List Op := [.make 0 A, .use 0, .ret 0]
example : check (St.init (· == 0)) callerArena = true := by decide
example : check (St.init (· == 0)) [.release 0] = false := by decide

/-- Swap on the same arena, then release once both are gone: accepted. -/
def sameArena : List Op := [.arena 0, .make 0 A, .make 1 A, .swap 0 1, .drop 0, .drop 1, .release 0, .make 2 A,
  .use 2, .drop 2, .kill 0]
example : check (St.init none') sameArena = true := by decide

end SafeCxx.Pmr
