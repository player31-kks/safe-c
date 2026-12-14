-- Safe C++ borrow rules: known bug patterns are rejected, their safe neighbours accepted, and the readings
-- of rules 2, 3 and 4 that are unsound, each with a run that reads freed memory or an overlap it misses.
import SafeCxx.Sound
namespace SafeCxx

open Ins

def cap : Nat := 4
def v : Base := .var 0
def s : Base := .var 1
def vv : Base := .var 2
def w : Base := .var 3
def x : Base := .var 4
def a : Base := .var 5
def b : Base := .var 6
def fV : Nat := 0
def fW : Nat := 1
def fB : Nat := 2

def pl (b : Base) (os : List Op := []) : Ex := ⟨.place b, os⟩
def ld (b : Base) (os : List Op := []) : Loan := applyOps cap os ⟨b, []⟩

/-! ## Invalidation (rule 4) -/

/-- `int& r = v[0]; v.push_back(1); r;` -/
theorem elem_then_push : check cap [bor 0 (pl v [.own]), modify (pl v), use 0] = false := by decide +kernel
theorem elem_no_push : check cap [bor 0 (pl v [.own]), use 0] = true := by decide +kernel

/-- `int& r = s.v[0]; s.v.push_back(1); r;` is rejected; `s.w.push_back(1)` instead is not (fields are disjoint). -/
theorem field_elem_push : check cap [bor 0 (pl s [.fld fV, .own]), modify (pl s [.fld fV]), use 0] = false := by decide +kernel
theorem field_elem_other : check cap [bor 0 (pl s [.fld fV, .own]), modify (pl s [.fld fW]), use 0] = true := by decide +kernel

/-- `int& r = vv[0][0]; vv[0].push_back({}); r;` -/
theorem nested_push : check cap [bor 0 (pl vv [.own, .own]), modify (pl vv [.own]), use 0] = false := by decide +kernel

/-- `auto& r = s.get(); s.b.push_back(1); r;`: a method result `s.**` may be inside `s.b`. -/
theorem method_then_field : check cap [bor 0 (pl s [.call]), modify (pl s [.fld fB]), use 0] = false := by decide +kernel

/-- `std::span<int> sp = v; auto it = sp.begin(); v.push_back(1); *it;`: the iterator adds nothing to `v.*`. -/
theorem iter_from_view : check cap [bor 0 (pl v [.own]), bor 1 ⟨.held 0, [.thru]⟩, modify (pl v), use 1] = false := by decide +kernel
theorem iter_from_view_loan : (applyOps cap [.thru] (ld v [.own])) = ld v [.own] := by decide +kernel

/-- `vector<int>& r = v; v.push_back(1); r;`: the object itself stays put. -/
theorem whole_then_push : check cap [bor 0 (pl v), modify (pl v), use 0] = true := by decide +kernel

/-- A path past the cap: `s.a.b.c.d` with cap 4 saturates, and any change under it invalidates it. -/
theorem capped : check cap [bor 0 (pl s [.fld 0, .fld 1, .fld 2, .fld 3, .fld 4]), modify (pl s [.fld 0, .fld 1, .fld 2, .fld 3]), use 0] = false := by decide +kernel

/-- `auto& a = vv[1]; vv[0].push_back(x); a;`: `vv.*` against `vv.*` names the same element or a sibling,
and changing an element never moves it or a sibling. Accepted. -/
theorem rows : check cap [bor 0 (pl vv [.own]), modify (pl vv [.own]), use 0] = true := by decide +kernel

/-- `auto it = vv.begin(); auto& other = vv[1]; (*it).push_back(1); other;` (range-for over rows). Accepted;
but `int& y = vv[1][0]` in place of `other` is rejected (it may be inside the row that grew). -/
theorem range_rows : check cap [bor 0 (pl vv [.own]), bor 1 (pl vv [.own]), modify ⟨.held 0, [.thru]⟩, use 1] = true := by decide +kernel
theorem range_rows_inner : check cap [bor 0 (pl vv [.own]), bor 1 (pl vv [.own, .own]), modify ⟨.held 0, [.thru]⟩, use 1] = false := by decide +kernel

/-! ## Call exclusivity (rule 5) -/

/-- `f(v, v[0])` with `f(vector<int>&, const int&)`. -/
theorem call_alias : callOk [⟨true, [ld v]⟩, ⟨false, [ld v [.own]]⟩] = false := by decide +kernel
theorem call_disjoint : callOk [⟨true, [ld v]⟩, ⟨false, [ld w [.own]]⟩] = true := by decide +kernel
theorem call_fields : callOk [⟨true, [ld s [.fld fV]]⟩, ⟨false, [ld s [.fld fW, .own]]⟩] = true := by decide +kernel
theorem call_both_const : callOk [⟨false, [ld v]⟩, ⟨false, [ld v [.own]]⟩] = true := by decide +kernel

/-! ## Scope (rule 6) -/

/-- `int* p; { int x; p = &x; } *p;` -/
theorem scope_end : check cap [bor 0 (pl x), endScope x, use 0] = false := by decide +kernel
/-- `try { int x; p = &x; throw 1; } catch (...) { *p; }`: the throw ends the scope of `x`. -/
theorem scope_throw : check cap [bor 0 (pl x [.fld 0]), endScope x, endScope v, use 0] = false := by decide +kernel
/-- Borrowing a variable whose scope ended gives a dead borrow. -/
theorem scope_late : check cap [endScope x, bor 0 (pl x), use 0] = false := by decide +kernel
theorem scope_other : check cap [bor 0 (pl x), endScope v, use 0] = true := by decide +kernel

/-! ## Bad runs -/

def h0 : Heap := ⟨fun _ _ => 0, fun _ _ => 0⟩
/-- `h0` with the place `(b, q)` moved. -/
def bump (b : Base) (q : List CEl) : Heap := ⟨fun b' c => if b' = b ∧ c = q then 1 else 0, fun _ _ => 0⟩

theorem bump_write {b p q} (hu : UnderBuf p q) : Write b p h0 (bump b q) where
  frame b' c hn := by
    refine ⟨?_, rfl⟩
    show (if b' = b ∧ c = q then 1 else 0) = 0
    rw [if_neg]; rintro ⟨rfl, rfl⟩; obtain ⟨m, k, n, rfl⟩ := hu; exact hn ⟨rfl, ⟨_, rfl⟩⟩
  inline c hn := by
    show (if b = b ∧ c = q then 1 else 0) = 0
    rw [if_neg]; rintro ⟨-, rfl⟩; exact hn hu

theorem bump_moved (b q) : (bump b q).addr b q ≠ h0.addr b q := by simp [bump, h0]

/-! ## `**` against `**` must not continue rule 4's walk

`struct S { vector<int> v; vector<int>& vec() { return v; } int& first() { return v[0]; } };`
`vector<int>& w = s.vec(); const int& r = s.first(); w.push_back(1); r;`: both are `s.**`, and they name
different places (`s.v` and an element of it). This was a hole in the compiler; the walk now stops at `**`. -/

def q0 : List CEl := [.fld fV, .elem 0]
def vecFirst : List Ins := [bor 0 (pl s [.call]), bor 1 (pl s [.call]), modify ⟨.held 0, []⟩, use 1]

theorem vecFirst_stated : checkStated cap vecFirst = true := by decide +kernel
theorem vecFirst_fixed : check cap vecFirst = false := by decide +kernel

theorem vecFirst_bad : Bad (CSt.init h0) vecFirst := by
  refine .step (.bor (cs := [(s, [.fld fV])]) (.place (.call [.fld fV] .nil))) ?_
  refine .step (.bor (cs := [(s, q0)]) (.place (.call q0 .nil))) ?_
  refine .step (.modify (cs := [(s, [.fld fV])]) (b := s) (p := [.fld fV]) (.held (.cons ⟨rfl, .nil⟩ .nil))
    (List.mem_singleton.2 rfl) (bump_write ⟨[], 0, [], rfl⟩)) ?_
  exact .use (x := (s, q0, 0)) (List.mem_singleton.2 rfl) (Or.inr (bump_moved s q0))

/-- In general: a write at a place of `s.**` moves a place of `s.**` that the continued walk keeps. -/
theorem stated_unsound : ∃ Q P q p h h', Conc Q q ∧ Conc P p ∧ Write s p h h' ∧ h'.addr s q ≠ h.addr s q ∧
    flagStated cap ⟨s, Q⟩ ⟨s, P⟩ = false :=
  ⟨[.any], [.any], q0, [.fld fV], h0, bump s q0, conc_one_any q0, conc_one_any _,
    bump_write ⟨[], 0, [], rfl⟩, bump_moved s q0, by decide +kernel⟩

/-! ## Element access through an iterator or view must add nothing

`auto it = vv.begin();` is `vv.*` and already names an element. If `*it` then added another `*`:
`const int& y = vv[0][0]; auto it = vv.begin(); (*it).push_back(1); y;` gives `P = vv.*.*` equal to
`Q = vv.*.*`, and the walk keeps `y`, which pointed into the row that grew. With `*it` adding nothing
(`thru`) the program is rejected, and its run is bad. -/

def overDeep (o : Op) : List Ins := [bor 0 (pl vv [.own, .own]), bor 1 (pl vv [.own]), modify ⟨.held 1, [o]⟩, use 0]

theorem overDeep_accepted : check cap (overDeep .own) = true := by decide +kernel
theorem overDeep_thru : check cap (overDeep .thru) = false := by decide +kernel

theorem overDeep_bad : Bad (CSt.init h0) (overDeep .thru) := by
  refine .step (.bor (cs := [(vv, [.elem 0, .elem 0])]) (.place (.own 0 (.own 0 .nil)))) ?_
  refine .step (.bor (cs := [(vv, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .step (.modify (cs := [(vv, [.elem 0])]) (b := vv) (p := [.elem 0])
    (.held (.cons ⟨rfl, .thru (c0 := []) 0 .nil⟩ .nil)) (List.mem_singleton.2 rfl)
    (bump_write (q := [.elem 0, .elem 0]) ⟨[], 0, [], rfl⟩)) ?_
  exact .use (x := (vv, [.elem 0, .elem 0], 0)) (List.mem_singleton.2 rfl) (Or.inr (bump_moved _ _))

/-! ## Rule 3 with a one-element `**` is unsound

`s.get().a` and `s.self().b` are `s.**.a` and `s.**.b`. Compared element by element with `**` matching one
element, they are disjoint; but `get()` may return `s.b`, and then the first is inside the second. -/

theorem elementwise_unsound : ovElem [.any, .fld 0] [.any, .fld 1] = false ∧
    Conc [.any, .fld 0] [.fld 1, .fld 0] ∧ Conc [.any, .fld 1] [.fld 1] ∧ [CEl.fld 1] <+: [.fld 1, .fld 0] :=
  ⟨by decide +kernel, .any [.fld 1] (.fld .nil), .any [] (.fld .nil), ⟨[.fld 0], rfl⟩⟩

/-- With `**` matching the rest, as the checker does, they may overlap and `f(s.get().a, s.self().b)` with a
mutable first argument is rejected. -/
theorem tail_rejects : callOk [⟨true, [ld s [.call, .fld 0]]⟩, ⟨false, [ld s [.call, .fld 1]]⟩] = false := by decide +kernel

/-- The cost: `f(v[0].x, v[1].y)` with a mutable first argument is rejected too. -/
theorem tail_cost : callOk [⟨true, [ld v [.own, .fld 0]]⟩, ⟨false, [ld v [.own, .fld 1]]⟩] = false := by decide +kernel

/-! ## Outside the model: shared ownership

`auto b = a; int& y = (*a)[0]; b->push_back(1); y;` with `a` a `shared_ptr<vector<int>>`: the loans are on
different bases, so rules 3 and 4 call them disjoint, and the checker accepts it. The heap here gives each
base its own storage, so it says nothing about this program; whether the compiler stops it some other way
(for example by refusing non-const access through a shared pointer) is not modeled. -/
theorem shared_accepted : check cap [bor 0 (pl a [.call, .own]), modify (pl b [.call]), use 0] = true := by decide +kernel


/-! ## Named lambdas that capture by reference

`auto f = [&v] { ... };` is a view that borrows `v` itself (`bor 1 (pl v)`), and a call `f()` is a write
through it (`modify ⟨.held 1, []⟩`), whatever the body does. -/

/-- `int& e = v[0]; auto f = [&v] { v.push_back(1); }; f(); e;` -/
theorem named_lambda_call_ends_elem :
    check cap [bor 0 (pl v [.own]), bor 1 (pl v), modify ⟨.held 1, []⟩, use 0] = false := by decide +kernel
/-- `auto f = [&v] { ... }; f(); f();`: the lambda's own borrow of `v` survives its calls. -/
theorem named_lambda_called_twice :
    check cap [bor 1 (pl v), modify ⟨.held 1, []⟩, use 1, modify ⟨.held 1, []⟩, use 1] = true := by decide +kernel
/-- A field captured by another lambda is untouched: `auto f = [&w] {...}; int& e = v[0]; f(); e;` -/
theorem named_lambda_other_var :
    check cap [bor 0 (pl v [.own]), bor 1 (pl w), modify ⟨.held 1, []⟩, use 0] = true := by decide +kernel

/-- A named lambda handed to an algorithm is a mutable argument holding a loan on each capture:
`auto f = [&v] {...}; std::for_each(v.begin(), v.end(), f);` overlaps the iterators. -/
theorem named_lambda_algorithm_overlap :
    callOk [⟨true, [ld v]⟩, ⟨false, [ld v [.own]]⟩, ⟨false, [ld v [.own]]⟩] = false := by decide +kernel
/-- `auto f = [&w] {...}; std::for_each(v.begin(), v.end(), f);` -/
theorem named_lambda_algorithm_other :
    callOk [⟨true, [ld w]⟩, ⟨false, [ld v [.own]]⟩, ⟨false, [ld v [.own]]⟩] = true := by decide +kernel
/-- Passing it is a call: `int& e = v[0]; std::for_each(w.begin(), w.end(), f); e;` with `f` capturing `v`. -/
theorem named_lambda_passed_ends_elem :
    check cap [bor 0 (pl v [.own]), bor 1 (pl v), modify ⟨.held 1, []⟩, use 0] = false := by decide +kernel


/-! ## Iterator ranges

`f(It a, std::reverse_iterator<It> b)` called as `f(v.begin(), v.rbegin())`: two writable iterators
into `v`, of different ranges. -/

def itV (r : Nat) : RArg := (⟨true, [ld v [.own]]⟩, some r)

/-- Different ranges overlapping: rejected. -/
theorem range_other_rejects : callOkR [itV 0, itV 1] = false := by decide +kernel
/-- One range (`first`, `last`): accepted, and the callee shares their loans. -/
theorem range_same_accepts : callOkR [itV 0, itV 0] = true := by decide +kernel
/-- Different ranges into different containers: accepted. -/
theorem range_other_disjoint : callOkR [itV 0, (⟨true, [ld w [.own]]⟩, some 1)] = true := by decide +kernel

/-- The unsound reading: exempt every pair of iterators, whatever their range. It accepts the call above,
whose arguments are not exclusive, while the callee's body still assumes different ranges are apart. -/
def compatAllIters (a b : RArg) : Bool := (a.2.isSome && b.2.isSome) || compat a.1 b.1
def callOkAllIters : List RArg → Bool
  | [] => true
  | a :: as => as.all (compatAllIters a) && callOkAllIters as
theorem allIters_accepts : callOkAllIters [itV 0, itV 1] = true := by decide +kernel
theorem allIters_not_excl : compat (itV 0).1 (itV 1).1 = false := by decide +kernel

end SafeCxx
