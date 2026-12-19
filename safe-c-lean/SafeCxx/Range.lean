-- Safe C++ iterator ranges: what the compiler's checks on a range give the proof, and the callee rule that
-- the call-site exemption relies on. Partial: see README, "Iterator ranges".
import SafeCxx.Flow
namespace SafeCxx

open Ins

/-! ## One container per range end pair

The compiler accepts a range end only if its loans and its partner's have the same path, of at most one element
step (SCX0003; `Checker.cpp`, "Depth(L) <= 1"). For an iterator that path is fields, then the `*` of `begin()`.
Such a path names one container: every place in it is element `k` of the same place, whatever `k`. So the two
ends point into one container, and the callee may treat them as elements of one. -/

def fieldsStar (fs : List Nat) : List El := fs.map El.fld ++ [.star]

theorem conc_fieldsStar : ∀ (fs : List Nat) {c}, Conc (fieldsStar fs) c → ∃ k, c = fs.map CEl.fld ++ [.elem k]
  | [], c, h => by
    simp only [fieldsStar, List.map_nil, List.nil_append] at h
    cases h with | star k h0 => cases h0; exact ⟨k, rfl⟩
  | f :: fs, c, h => by
    simp only [fieldsStar, List.map_cons, List.cons_append] at h
    cases h with
    | fld h0 => obtain ⟨k, rfl⟩ := conc_fieldsStar fs h0; exact ⟨k, rfl⟩

/-- Two iterators the compiler accepts as one range end pair point to elements of one container. -/
theorem range_one_container {cap : Nat} {fs : List Nat} {c c' : List CEl} (hl : fs.length + 1 < cap)
    (h : ConcC cap (fieldsStar fs) c) (h' : ConcC cap (fieldsStar fs) c') :
    ∃ k k', c = fs.map CEl.fld ++ [.elem k] ∧ c' = fs.map CEl.fld ++ [.elem k'] := by
  have hlen : (fieldsStar fs).length < cap := by simp [fieldsStar]; omega
  rcases h with ⟨-, h⟩ | ⟨hc, -⟩
  · rcases h' with ⟨-, h'⟩ | ⟨hc, -⟩
    · obtain ⟨k, rfl⟩ := conc_fieldsStar fs h; obtain ⟨k', rfl⟩ := conc_fieldsStar fs h'; exact ⟨k, k', rfl, rfl⟩
    · omega
  · omega

/-- Rule 5 sees the range end and the container alike: comparing `v.*` with any loan is comparing `v`. So
reading a range as one argument for its container (`f(v.begin(), v.end())` as `f(v)`) changes no verdict of
rule 5 against the other arguments. -/
theorem ov_fieldsStar : ∀ (fs : List Nat) (q : List El), ov (fieldsStar fs) q = ov (fs.map El.fld) q
  | [], q => by cases q with | nil => rfl | cons e q => cases e <;> rfl
  | f :: fs, q => by
    cases q with
    | nil => rfl
    | cons e q =>
      cases e <;> simp only [fieldsStar, List.map_cons, List.cons_append, ov] at * <;>
        first | rfl | (have := ov_fieldsStar fs q; simp only [fieldsStar] at this; rw [this])

/-! ## The callee rule

`int f(It a, It b, It c, It d)` with four iterators of one type: the callee treats them as one range, so each
holds the loans of all four, and a change through `c` ends a borrow taken through `a`. Modeled as one base `g`
(the container) that every iterator reaches with `*`. Two iterator pairs from one vector, a borrow of
`b->kids[0]` kept across `a->kids.push_back(...)`, is rejected; checked with each iterator its own parameter
(what the call-site exemption alone would assume), it is accepted, and `a` and `b` may be one element. -/

def gR : Base := .param 0
def fKids : Nat := 7

theorem range_callee_rejects :
    check cap [bor 0 ⟨.place gR, [.own, .fld fKids, .own]⟩, modify ⟨.place gR, [.own, .fld fKids]⟩, use 0] = false := by
  decide +kernel

theorem range_split_callee_accepts :
    check cap [bor 0 ⟨.place (.param 1), [.own, .fld fKids, .own]⟩, modify ⟨.place (.param 0), [.own, .fld fKids]⟩,
      use 0] = true := by decide +kernel

end SafeCxx
