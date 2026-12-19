-- Safe C++ borrow rules: known bug patterns are rejected, their safe neighbours accepted, and the readings
-- of rules 2, 3 and 4 that are unsound, each with a run that reads freed memory or an overlap it misses.
import SafeCxx.Recv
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

/-! ## Out-parameters -/

/-- `std::vector<std::string_view> out; { std::string x; keep(out, x); } out[0];`: after the call the
container's elements hold `x`'s loan too, so the use after `x`'s scope ends is rejected. -/
theorem outparam_flow : check cap [bor 0 (pl v [.own]), bor 1 (pl x), outFlow [0] [1], endScope x, use 0] = false := by
  decide +kernel
/-- Without the flow the same program passes: this is the hole a call that stores into its argument opens. -/
theorem outparam_no_flow : check cap [bor 0 (pl v [.own]), bor 1 (pl x), endScope x, use 0] = true := by
  decide +kernel
/-- Used while `x` lives, it is accepted; and a call storing nothing into `out` adds nothing. -/
theorem outparam_live : check cap [bor 0 (pl v [.own]), bor 1 (pl x), outFlow [0] [1], use 0, endScope x] = true := by
  decide +kernel
theorem outparam_none : check cap [bor 0 (pl v [.own]), bor 1 (pl x), outFlow [0] [], endScope x, use 0] = true := by
  decide +kernel

/-! ## co_await -/

/-- `const int& r = v[0]; co_await t; r;`: a borrow of a frame place stays valid across a suspension. -/
theorem await_keeps : check cap [bor 0 (pl v [.own]), suspend, use 0] = true := by decide +kernel
/-- The suspension drops no fact: `r = v[0]; co_await t; v.push_back(1); r;` is still rejected. -/
theorem await_then_push : check cap [bor 0 (pl v [.own]), suspend, modify (pl v), use 0] = false := by
  decide +kernel
/-- Nor does it end a scope that ended before it: `{ int x; r = &x; } co_await t; r;` is rejected. -/
theorem await_after_scope : check cap [bor 0 (pl x), endScope x, suspend, use 0] = false := by decide +kernel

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

/-! ## A value holding several borrows

`struct Node { std::vector<Node> children; };`
`std::vector<std::span<Node>> views{std::span(roots), std::span(roots[0].children)};` holds a borrow of
`roots.*` and one of `roots.*.children.*`: the second points inside an element the first points to.
`visit(views)` then runs `Node& y = views[1][0]; views[0][0].children.reserve(100); y;`, and the reserve
frees the buffer `y` is in. This was a hole in the compiler; the overlap rule (`multiOk`) closes it. -/

def roots : Base := .var 7
def others : Base := .var 8
def pv : Base := .param 0
def fC : Nat := 3
/-- `span<Node>`: writable, and a `Node` owns memory. -/
def wk : ElemKind := ⟨true, true⟩
/-- `span<const Node>` -/
def ck : ElemKind := ⟨false, true⟩
/-- `span<int>`: writable, but an `int` owns nothing. -/
def tk : ElemKind := ⟨true, false⟩

def mkViews (k : ElemKind) (second : Ex) : List Ins := [bor 1 (pl roots [.own]), bor 2 second, multi 0 [(1, k), (2, k)]]
def nestedViews (k : ElemKind) : List Ins := mkViews k (pl roots [.own, .fld fC, .own])
/-- `Node& y = views[1][0]; views[0][0].children.reserve(100); y;` in the function that made `views`. -/
def localBody : List Ins := [bor 3 ⟨.held 0, [.thru]⟩, modify ⟨.held 0, [.thru, .fld fC]⟩, use 3]

/-- In one function the union of loans is enough: `y` holds `roots.*.children.*`, which the reserve (at
`roots.*.children`) invalidates. Rejected even without the overlap rule. -/
theorem nested_views_local : checkFlow cap (nestedViews wk ++ localBody) = false := by decide +kernel
/-- With the second view into another vector the same code is accepted without the rule. -/
theorem disjoint_local : checkFlow cap (mkViews wk (pl others [.own]) ++ localBody) = true := by decide +kernel

/-- Building the value is accepted without the overlap rule and rejected with it. -/
theorem nested_views_flow : checkFlow cap (nestedViews wk) = true := by decide +kernel
theorem nested_views_rule : check cap (nestedViews wk) = false := by decide +kernel
/-- It is the second element that fails: `span(roots)` alone passes, and `span(roots[0].children)`
(`roots.*.children.*`) may overlap it (rule 3 stops at the first `*`). -/
theorem nested_views_first : multiOk [(wk, [ld roots [.own]])] = true := by decide +kernel
theorem nested_views_second : multiOk [(wk, [ld roots [.own]]), (wk, [ld roots [.own, .fld fC, .own]])] = false := by
  decide +kernel
/-- The fill constructor `vector<span<Node>>(2, s)`: one borrow twice overlaps itself. -/
theorem fill_rule : check cap [bor 1 (pl roots [.own]), multi 0 [(1, wk), (1, wk)]] = false := by decide +kernel
/-- Two writable spans of two different variables: their loans do not overlap, so the value is accepted. -/
theorem disjoint_views : check cap (mkViews wk (pl others [.own])) = true := by decide +kernel
/-- One writable span and one const span into it, in either order: the writable one may move memory, so it
is compared with the const one too. A rule that compares only when the element going in can move memory
would accept `{span<Node>(roots), span<const Node>(roots[0].children)}`, and `visit_bad_mixed` below is
its bad run. -/
theorem mixed_views : check cap [bor 1 (pl roots [.own]), bor 2 (pl roots [.own, .fld fC, .own]),
    multi 0 [(1, wk), (2, ck)]] = false := by decide +kernel
theorem mixed_views_rev : check cap [bor 1 (pl roots [.own]), bor 2 (pl roots [.own, .fld fC, .own]),
    multi 0 [(2, ck), (1, wk)]] = false := by decide +kernel
/-- Safe neighbours, accepted: `optional<span<Node>>` (one element), `span<const Node>`, `span<int>`. -/
theorem one_view : check cap [bor 1 (pl roots [.own]), multi 0 [(1, wk)]] = true := by decide +kernel
theorem const_views : check cap (nestedViews ck) = true := by decide +kernel
theorem int_views : check cap (nestedViews tk) = true := by decide +kernel

/-- The body of `visit`, checked on its own: `y` is `pv.*`, the reserve is at `pv.*.children`, and rule 4
keeps `y` (a sibling element). Accepted. -/
def visitBody : List Ins := [bor 0 (pl pv [.own, .thru]), modify (pl pv [.own, .thru, .fld fC]), use 0]
theorem visit_accepted : check cap visitBody = true := by decide +kernel

/-- What the two borrows of `views` point to in the caller: `roots[0]` and `roots[0].children[0]`. -/
def nestedTs : List (Base × List CEl) := [(roots, [.elem 0]), (roots, [.elem 0, .fld fC, .elem 0])]
def σB : Base → List CEl → Base × List CEl := atElems pv nestedTs
/-- The real place of element 1 (`views[1][0]`). -/
def q1 : List CEl := [.fld 1, .elem 0, .fld fC, .elem 0]

/-- The reserve, through element 0 (a `span<Node>`): a write at `roots[0].children` that frees
`roots[0].children[0]`. -/
theorem nested_views_write (ks : List ElemKind) (hk : ks[0]? = some wk) :
    RealWrite σB pv ks pv [.elem 0, .fld fC] h0 (bump roots q1) := by
  refine ⟨bump_write (b := roots) (p := [.fld 1, .elem 0, .fld fC]) ⟨[], 0, [], rfl⟩, fun k r e _ hp he => ?_⟩
  simp only [List.cons.injEq, CEl.elem.injEq] at hp
  obtain ⟨rfl, rfl⟩ := hp
  rw [hk] at he; cases he; exact ⟨rfl, fun h => by cases h⟩

theorem q1_moved : (bump roots q1).addr roots q1 ≠ h0.addr roots q1 := bump_moved roots q1

/-- The run of `visit` on the caller's places, with element 0 a `span<Node>`: `y` reads freed memory. -/
theorem visit_bad_of (ks : List ElemKind) (hk : ks[0]? = some wk) :
    BadW (RealW σB (RealWrite σB pv ks)) (CSt.init (h0.view σB)) visitBody := by
  refine .step (.bor (cs := [(pv, [.elem 1])]) (.place (.own 1 (.thru (c0 := []) 1 .nil)))) ?_
  refine .step (.modify (cs := [(pv, [.elem 0, .fld fC])]) (b := pv) (p := [.elem 0, .fld fC])
    (.place (.own 0 (.thru (c0 := []) 0 (.fld .nil)))) (List.mem_singleton.2 rfl)
    ⟨h0, bump roots q1, rfl, rfl, nested_views_write ks hk⟩) ?_
  exact .use (x := (pv, [.elem 1], 0)) (List.mem_singleton.2 rfl) (Or.inr q1_moved)

theorem visit_bad : BadW (RealW σB (RealWrite σB pv [wk, wk])) (CSt.init (h0.view σB)) visitBody :=
  visit_bad_of _ rfl
/-- `{span<Node>(roots), span<const Node>(roots[0].children)}`: `const Node& y = views[1][0]` and the same
reserve. The const element is the one freed, so it must be compared too (`mixed_views`). -/
theorem visit_bad_mixed : BadW (RealW σB (RealWrite σB pv [wk, ck])) (CSt.init (h0.view σB)) visitBody :=
  visit_bad_of _ rfl

/-- What fails is the function's picture of its places: the reserve, a write at `pv.elem 0.children`,
moves element 1, which is not below it. -/
theorem nested_views_not_faithful : ¬ Faithful σB (RealWrite σB pv [wk, wk]) := fun hf =>
  q1_moved ((hf _ _ _ _ (nested_views_write _ rfl)).inline [.elem 1] fun ⟨_, _, _, he⟩ => by simp at he)

/-- The unsound reading in full: without the overlap rule the value is built, `visit` is accepted, and the
run is bad. With the rule the value is rejected (`nested_views_rule`). -/
theorem noRule_unsound : checkFlow cap (nestedViews wk) = true ∧ check cap visitBody = true ∧
    BadW (RealW σB (RealWrite σB pv [wk, wk])) (CSt.init (h0.view σB)) visitBody :=
  ⟨nested_views_flow, visit_accepted, visit_bad⟩

/-- The same places with `span<int>` or `span<const Node>` elements: the value passes the rule, and no run
of `visit` is bad (the reserve does not apply to an `int`; through a const view no write happens). -/
def nestedEs (k : ElemKind) : List (ElemKind × List Loan) :=
  [(k, [ld roots [.own]]), (k, [ld roots [.own, .fld fC, .own]])]
theorem nested_views_covers (k : ElemKind) : Covers cap (nestedEs k) nestedTs :=
  .cons ⟨_, List.mem_singleton.2 rfl, rfl, .inl ⟨by decide, .star 0 .nil⟩⟩
    (.cons ⟨_, List.mem_singleton.2 rfl, rfl, .inl ⟨by decide, .star 0 (.fld (.star 0 .nil))⟩⟩ .nil)

theorem visit_ints_safe (h : Heap) :
    ¬ BadW (RealW σB (RealWrite σB pv [tk, tk])) (CSt.init (h.view σB)) visitBody :=
  callee_sound_atElems (es := nestedEs tk) visit_accepted (by decide +kernel) (nested_views_covers tk) h
theorem visit_const_safe (h : Heap) :
    ¬ BadW (RealW σB (RealWrite σB pv [ck, ck])) (CSt.init (h.view σB)) visitBody :=
  callee_sound_atElems (es := nestedEs ck) visit_accepted (by decide +kernel) (nested_views_covers ck) h

/-- Two writable spans of `roots` and `others` (`disjoint_views`): wherever at run time the two spans
point, as long as each points inside its own loan, no run of `visit` is bad. -/
def disjointEs : List (ElemKind × List Loan) := [(wk, [ld roots [.own]]), (wk, [ld others [.own]])]
theorem disjoint_ok : multiOk disjointEs = true := by decide +kernel
theorem visit_disjoint_safe (ts : List (Base × List CEl)) (hcv : Covers cap disjointEs ts) (h : Heap) :
    ¬ BadW (RealW (atElems pv ts) (RealWrite (atElems pv ts) pv [wk, wk]))
      (CSt.init (h.view (atElems pv ts))) visitBody :=
  callee_sound_atElems visit_accepted disjoint_ok hcv h
/-- For example `roots[0]` and `others[0]`. -/
theorem visit_disjoint_safe0 (h : Heap) :
    ¬ BadW (RealW (atElems pv [(roots, [.elem 0]), (others, [.elem 0])])
      (RealWrite (atElems pv [(roots, [.elem 0]), (others, [.elem 0])]) pv [wk, wk]))
      (CSt.init (h.view (atElems pv [(roots, [.elem 0]), (others, [.elem 0])]))) visitBody :=
  visit_disjoint_safe [(roots, [.elem 0]), (others, [.elem 0])] (.cons ⟨_, List.mem_singleton.2 rfl, rfl, .inl ⟨by decide, .star 0 .nil⟩⟩
    (.cons ⟨_, List.mem_singleton.2 rfl, rfl, .inl ⟨by decide, .star 0 .nil⟩⟩ .nil)) h

/-- The same through whole programs: `main` builds the value at the call `visit({span(roots), second})`.
With `second` a span of `others` both bodies pass the checker, so by `program_sound` no run of the
program, from either function and on any heap, is bad. The overlapping `second` view is rejected at the call. -/
def visitFn : Fn := ⟨[.many [wk, wk]], visitBody.map .ins⟩
def progVisit (second : Ex) : Prog := fun f =>
  if f = 1 then visitFn else ⟨[], [.call 1 [.many [pl roots [.own], second]]]⟩
theorem visit_call_nested_views : checkP cap (progVisit (pl roots [.own, .fld fC, .own]))
    (progVisit (pl roots [.own, .fld fC, .own]) 0).body = false := by decide +kernel
theorem visit_call_disjoint_ok (f : Nat) : checkP cap (progVisit (pl others [.own])) (progVisit (pl others [.own]) f).body = true := by
  unfold progVisit; split <;> decide +kernel
theorem visit_call_disjoint_safe (f : Nat) (G : Heap) : ¬ PBad (progVisit (pl others [.own])) Fr.entry (CSt.init G)
    (progVisit (pl others [.own]) f).body :=
  program_sound visit_call_disjoint_ok f G

/-! ## Calls

`void push(std::vector<int>& p) { p.push_back(1); }` is function 1. The caller takes `int& r = v[0];`,
calls `push(v)` and then uses `r`. -/

def pushFn : Fn := ⟨[.ref ElemKind.top], [.ins (modify (pl (.param 0)))]⟩
def callerBody (arg : Base) : List PIns := [.ins (bor 0 (pl v [.own])), .call 1 [.ref (pl arg)], .ins (use 0)]
def progPush : Prog := fun f => if f = 1 then pushFn else ⟨[], callerBody v⟩

/-- The call writes through its argument, so it ends `r`: rejected. With `push(w)` it is accepted, and so is
`push` itself. -/
theorem call_ends_elem : checkP cap progPush (callerBody v) = false := by decide +kernel
theorem call_other_ok : checkP cap progPush (callerBody w) = true := by decide +kernel
theorem push_ok : checkP cap progPush pushFn.body = true := by decide +kernel

/-- Rule 5 at a call: `swap(v, v[0])` with a writable first parameter is rejected. -/
def progSwap : Prog := fun f => if f = 1 then ⟨[.ref ElemKind.top, .ref ⟨false, true⟩], []⟩ else ⟨[], []⟩
theorem call_overlap : checkP cap progSwap [.call 1 [.ref (pl v), .ref (pl v [.own])]] = false := by decide +kernel
theorem call_apart : checkP cap progSwap [.call 1 [.ref (pl v), .ref (pl w [.own])]] = true := by decide +kernel

/-- The rejected caller has a bad run: `push` moves `v[0]` and `r` reads it. So `program_sound` is not
vacuous, and what rejects this caller is the call's own step in the checker. -/
theorem callerBody_bad : PBad progPush Fr.entry (CSt.init h0) (callerBody v) := by
  refine .ins (.bor (cs := [(v, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .call (bs := [.ref (v, [])]) (s1 := { CSt.init h0 with h := bump v [.fld 0, .elem 0] })
    (.cons (.ref (cs := [(v, [])]) (.place .nil) (List.mem_singleton.2 rfl)) .nil)
    (fun _ _ _ _ => ⟨fun _ => rfl, fun h => by cases h⟩) ?_ ?_
  · refine .ins (.modify (cs := [(.param 0, [])]) (b := .param 0) (p := []) (.place .nil)
      (List.mem_singleton.2 rfl) ⟨rfl, bump_write ⟨[], 0, [], rfl⟩, fun h => by cases h⟩) .nil
  · exact .use (x := (v, [.elem 0], 0)) (List.mem_singleton.2 rfl) (Or.inr (bump_moved v [.fld 0, .elem 0]))

/-! ## Range-for: a distinct element each pass

`for (auto& row : rows) views.push_back(std::span(row));` with `rows` a `vector<vector<Node>>`, unrolled by
`rangeFor`: the iterator is borrow 10, `row` borrow 11, the span of pass `k` borrow `20 + k`, and `views` is
built from the spans after the loop (`multi 30`). -/

def rowsB : Base := .var 9
def spanRow (k : Nat) : List Ins := [bor (20 + k) ⟨.held 11, [.own]⟩]
def viewsOf (ids : List Nat) : Ins := multi 30 (ids.map fun i => (i, wk))
def loopViews (n : Nat) (body : Nat → List Ins) : List Ins := rangeFor 10 11 rowsB [] n body

/-- Accepted: pass `k`'s span is `rows.[k].*`, and spans of different passes do not overlap. -/
theorem loop_views_ok : check cap (loopViews 3 spanRow ++ [viewsOf [20, 21, 22]]) = true := by decide +kernel
/-- Without pass indices (`row` as `rows.*`, the compiler before the loop rule) it is rejected. -/
theorem loop_views_star : check cap [bor 11 (pl rowsB [.own]), bor 20 ⟨.held 11, [.own]⟩,
    bor 11 (pl rowsB [.own]), bor 21 ⟨.held 11, [.own]⟩, viewsOf [20, 21]] = false := by decide +kernel
/-- Two views of one pass's element still overlap: `views.push_back(span(row)); views.push_back(span(row));`. -/
theorem loop_views_twice : check cap (loopViews 2 (fun k => [bor (20 + 2 * k) ⟨.held 11, [.own]⟩,
    bor (21 + 2 * k) ⟨.held 11, [.own]⟩]) ++ [viewsOf [20, 21, 22, 23]]) = false := by decide +kernel
/-- Changing the element of the pass before taking its span (`row.push_back(n); views.push_back(span(row));`)
keeps the iterator and the other passes' spans. -/
theorem loop_change_row : check cap (loopViews 2 (fun k => modify ⟨.held 11, []⟩ :: spanRow k) ++
    [viewsOf [20, 21]]) = true := by decide +kernel
/-- The other order, `views.push_back(span(row)); row.push_back(n);`, moves what the span points to: rejected. -/
theorem loop_span_then_change : check cap (loopViews 2 (fun k => spanRow k ++ [modify ⟨.held 11, []⟩]) ++
    [viewsOf [20, 21]]) = false := by decide +kernel
/-- `rows.push_back({})` in the body may reallocate: it ends the iterator, and the next pass (or the loop's
last test) uses it. Rejected with one pass or two. -/
theorem loop_push_rows : check cap (loopViews 2 (fun k => spanRow k ++ [modify (pl rowsB)])) = false := by decide +kernel
theorem loop_push_rows_one : check cap (loopViews 1 (fun k => spanRow k ++ [modify (pl rowsB)])) = false := by decide +kernel
/-- Nested loops over `rows`: the inner pass index repeats on every outer pass, and the spans of `y` overlap. -/
theorem loop_nested : check cap (loopViews 2 (fun k => rangeFor 12 13 rowsB [] 2
    (fun j => [bor (20 + 2 * k + j) ⟨.held 13, [.own]⟩])) ++ [viewsOf [20, 21, 22, 23]]) = false := by decide +kernel
/-- Two loops over `rows` into one container: each element is put in twice. -/
theorem loop_twice : check cap (loopViews 2 spanRow ++
    rangeFor 12 13 rowsB [] 2 (fun j => [bor (22 + j) ⟨.held 13, [.own]⟩]) ++ [viewsOf [20, 21, 22, 23]]) = false := by
  decide +kernel
/-- A view of `rows` itself next to the views of its elements. -/
theorem loop_whole : check cap (loopViews 2 spanRow ++ [bor 22 (pl rowsB [.own]), viewsOf [20, 21, 22]]) = false := by
  decide +kernel

/-- The same as a whole program: `main` fills the views in a loop and calls `visit(views)`. Both bodies pass the
checker, so by `program_sound` no run is bad. -/
def progLoop : Prog := fun f =>
  if f = 1 then visitFn else ⟨[], (loopViews 2 spanRow).map .ins ++ [.call 1 [.many [⟨.held 20, []⟩, ⟨.held 21, []⟩]]]⟩
theorem loop_call_ok (f : Nat) : checkP cap progLoop (progLoop f).body = true := by
  unfold progLoop; split <;> decide +kernel
theorem loop_call_safe (f : Nat) (G : Heap) : ¬ PBad progLoop Fr.entry (CSt.init G) (progLoop f).body :=
  program_sound loop_call_ok f G

/-! ## A lambda passed straight to an algorithm

`std::for_each(v.begin(), v.end(), [&](int& e) { e = 0; c.push_back(1); })`: the algorithm (function 1) writes
elements of its range, which are `int`s and move nothing (`tk`), and the lambda pushes to its capture. -/

def algBody : List PIns := [.ins (modify (pl (.param 0) [.own])), .ins (modify (pl (.param 1)))]
def progAlg (l : Lam) : Prog := fun f =>
  if f = 1 then ⟨.ref tk :: l.pars, algBody⟩ else ⟨[], [.call 1 (.ref (pl v) :: l.args)]⟩

/-- Capturing `v`, the range being walked: rejected (rule 5 between the capture and the range). -/
theorem alg_capture_range : checkP cap (progAlg ⟨[(pl v, wk)]⟩) (progAlg ⟨[(pl v, wk)]⟩ 0).body = false := by
  decide +kernel
/-- Capturing `out`, apart from `v`: accepted, and no run is bad. -/
theorem alg_capture_out_ok (f : Nat) : checkP cap (progAlg ⟨[(pl w, wk)]⟩) (progAlg ⟨[(pl w, wk)]⟩ f).body = true := by
  unfold progAlg; split <;> decide +kernel
theorem alg_capture_out_safe (f : Nat) (G : Heap) :
    ¬ PBad (progAlg ⟨[(pl w, wk)]⟩) Fr.entry (CSt.init G) (progAlg ⟨[(pl w, wk)]⟩ f).body :=
  program_sound alg_capture_out_ok f G

/-! Captures must be compared with each other too, not only with the range. `int& e = v[0];
std::for_each(w.begin(), w.end(), [&](int) { v.push_back(1); (void)e; });`: the lambda captures `v` (written)
and `e` (read, a loan `v.*`). Its body, checked with each capture as its own reference, is accepted; a rule
that compares the captures only with the range `w` accepts the call; and the run reads freed memory. -/

def lamVE : Lam := ⟨[(pl v, wk), (⟨.held 0, []⟩, ⟨false, false⟩)]⟩
def algVEBody : List PIns := [.ins (bor 0 (pl (.param 2))), .ins (modify (pl (.param 1))), .ins (use 0)]
def progVE : Prog := fun f =>
  if f = 1 then ⟨.ref tk :: lamVE.pars, algVEBody⟩ else ⟨[], [.ins (bor 0 (pl v [.own])), .call 1 (.ref (pl w) :: lamVE.args)]⟩

/-- The rule as the call-site rule with the captures as extra arguments rejects it; the body passes. -/
theorem alg_captures_overlap : checkP cap progVE (progVE 0).body = false := by decide +kernel
theorem alg_captures_body_ok : checkP cap progVE algVEBody = true := by decide +kernel

/-- Captures compared only with the range. -/
def algStepRangeOnly (cap : Nat) (st : St) (kr : Par) (range : CArg) (l : Lam) : Option St :=
  match evalArg cap st range kr, evalArgs cap st l.args l.pars with
  | some R, some Cs => if Cs.all (compat R) then some (kill st (callKill cap (R :: Cs))) else none
  | _, _ => none

def stE : St := (stepA cap (flag cap) multiOk St.init (bor 0 (pl v [.own]))).getD St.init
theorem rangeOnly_accepts : (algStepRangeOnly cap stE (.ref tk) (.ref (pl w)) lamVE).isSome = true := by decide +kernel
theorem alg_rejects : (algStep cap stE (.ref tk) (.ref (pl w)) lamVE).isNone = true := by decide +kernel

theorem algVE_bad : PBad progVE Fr.entry (CSt.init h0) (progVE 0).body := by
  refine .ins (.bor (cs := [(v, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .callIn (bs := [.ref (w, []), .ref (v, []), .ref (v, [.elem 0])])
    (.cons (.ref (cs := [(w, [])]) (.place .nil) (List.mem_singleton.2 rfl))
      (.cons (.ref (cs := [(v, [])]) (.place .nil) (List.mem_singleton.2 rfl))
        (.cons (.ref (cs := [(v, [.elem 0])]) (.held (.cons ⟨rfl, .nil⟩ .nil)) (List.mem_singleton.2 rfl)) .nil)))
    (fun _ _ _ _ => ⟨fun _ => rfl, fun h => by cases h⟩) ?_
  refine .ins (.bor (cs := [(.param 2, [])]) (.place .nil)) ?_
  refine .ins (.modify (cs := [(.param 1, [])]) (b := .param 1) (p := []) (h' := bump v [.fld 0, .elem 0])
    (.place .nil) (List.mem_singleton.2 rfl) ⟨rfl, bump_write ⟨[], 0, [], rfl⟩, fun h => by cases h⟩) ?_
  exact .use (x := (.param 2, [], 0)) (List.mem_singleton.2 rfl) (Or.inr (bump_moved v [.fld 0, .elem 0]))


/-! ## Recipients

`twoBody` is a function of two writable references to vectors of vectors,
`void g(std::vector<std::vector<int>>& p, std::vector<std::vector<int>>& q) { auto& y = q[0]; p.push_back({}); (void)y; }`.
Checked on its own it is accepted: `p` and `q` are different parameters. Its run reads freed memory when `q` is
`p` or inside it. It is the constructor a library runs, and the callback a library calls, below. -/

def twoBody : List RIns := [.ins (bor 0 (pl (.param 1) [.own])), .ins (modify (pl (.param 0))), .ins (use 0)]

/-! ### A constructor the library runs (`emplace_back`)

`v.emplace_back(a, b)` with `a` a view of `roots` and `b` a view of `roots[0]`, both writable: the library
forwards both to the constructor (function 1). `w` stands for `v`, which the call may reallocate. -/

def fwdMain : List RIns := [.ins (bor 1 (pl v)), .ins (bor 2 (pl v [.own])), .fwd (pl w) 3 ck 1 [1, 2]]
def progFwd (k : ElemKind) : RProg := fun f => if f = 1 then ⟨[.ref k, .ref k], twoBody⟩ else ⟨[], fwdMain⟩

/-- With the constructor's kinds the call is rejected; the constructor's body is accepted on its own. -/
theorem fwd_rejects : checkR cap (progFwd wk) fwdMain = false := by decide +kernel
theorem fwd_ctor_ok : checkR cap (progFwd wk) twoBody = true := by decide +kernel

/-- The unsound reading: forwarded arguments taken as read-only (the library function's `Args&&...`, which
writes nothing itself). The checker then accepts every function of the program. -/
theorem fwd_asConst_accepts (f : Nat) : checkR cap (progFwd ck) (progFwd ck f).body = true := by
  unfold progFwd; split <;> decide +kernel

/-- And the program it accepted, run with the constructor the library really calls, reads freed memory. -/
theorem fwd_asConst_bad : PBad (progFwd wk).elab Fr.entry (CSt.init h0) (fwdMain.flatMap (RIns.elab (progFwd ck))) := by
  refine .ins (.bor (cs := [(v, [])]) (.place .nil)) ?_
  refine .ins (.bor (cs := [(v, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .callIn (bs := [.ref (v, []), .ref (v, [.elem 0])])
    (.cons (.ref (cs := [(v, [])]) (.held (.cons ⟨rfl, .nil⟩ .nil)) (List.mem_singleton.2 rfl))
      (.cons (.ref (cs := [(v, [.elem 0])]) (.held (.cons ⟨rfl, .nil⟩ .nil)) (List.mem_singleton.2 rfl)) .nil))
    (fun _ _ _ _ => ⟨fun _ => rfl, fun h => by cases h⟩) ?_
  refine .ins (.bor (cs := [(.param 1, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .ins (.modify (cs := [(.param 0, [])]) (b := .param 0) (p := []) (h' := bump v [.fld 0, .elem 0, .elem 0])
    (.place .nil) (List.mem_singleton.2 rfl) ⟨rfl, bump_write ⟨[], 0, [.elem 0], rfl⟩, fun h => by cases h⟩) ?_
  exact .use (x := (.param 1, [.elem 0], 0)) (List.mem_singleton.2 rfl)
    (Or.inr (bump_moved v [.fld 0, .elem 0, .elem 0]))

/-! ### A callback the library calls (`std::sort`, `std::equal`)

The library calls the user's function 1 on elements of `v` (`v.*`), possibly the same element for both
parameters. -/

def cbMain : List RIns := [.callback 1 (pl v [.own])]
def progCb (k : ElemKind) : RProg := fun f => if f = 1 then ⟨[.ref k, .ref k], twoBody⟩ else ⟨[], cbMain⟩

/-- Writable parameters are rejected at the callback; read-only ones are accepted, and then no run is bad. -/
theorem callback_writable_rejected : checkR cap (progCb wk) cbMain = false := by decide +kernel
theorem callback_const_ok (f : Nat) : checkR cap (progCb ck) (progCb ck f).body = true := by
  unfold progCb; split <;> decide +kernel
theorem callback_const_safe (f : Nat) (G : Heap) : ¬ PBad (progCb ck).elab Fr.entry (CSt.init G) ((progCb ck).elab f).body :=
  recipients_sound callback_const_ok f G

/-- The unsound reading: a callback may take writable parameters. There is no checked call site, so nothing
compares them: the step is the call without the overlap check. It accepts, and so does the callback's body. -/
def callbackUnchecked (cap : Nat) (P : RProg) (st : St) (f : Nat) (e : Ex) : Option St :=
  (evalArgs cap st ((P f).params.map fun _ => .ref e) (P f).params).map fun as => kill st (callKill cap as)
theorem callback_unchecked_accepts : (callbackUnchecked cap (progCb wk) St.init 1 (pl v [.own])).isSome = true := by
  decide +kernel
theorem callback_body_ok : checkR cap (progCb wk) twoBody = true := by decide +kernel

/-- The library hands the same element to both parameters, and the run reads freed memory. -/
theorem callback_writable_bad : PBad (progCb wk).elab Fr.entry (CSt.init h0) (cbMain.flatMap (RIns.elab (progCb wk))) := by
  refine .callIn (bs := [.ref (v, [.elem 0]), .ref (v, [.elem 0])])
    (.cons (.ref (cs := [(v, [.elem 0])]) (.place (.own 0 .nil)) (List.mem_singleton.2 rfl))
      (.cons (.ref (cs := [(v, [.elem 0])]) (.place (.own 0 .nil)) (List.mem_singleton.2 rfl)) .nil))
    (fun _ _ _ _ => ⟨fun _ => rfl, fun h => by cases h⟩) ?_
  refine .ins (.bor (cs := [(.param 1, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .ins (.modify (cs := [(.param 0, [])]) (b := .param 0) (p := []) (h' := bump v [.fld 0, .elem 0, .elem 0])
    (.place .nil) (List.mem_singleton.2 rfl) ⟨rfl, bump_write ⟨[], 0, [], rfl⟩, fun h => by cases h⟩) ?_
  exact .use (x := (.param 1, [.elem 0], 0)) (List.mem_singleton.2 rfl)
    (Or.inr (bump_moved v [.fld 0, .elem 0, .elem 0]))

/-! ### The other recipients, on the spike programs

`progR ps main`: function 1 takes `ps` (its body does not matter to the caller), function 0 runs `main`. -/

def progR (ps : List Par) (main : List RIns) : RProg := fun f => if f = 1 then ⟨ps, []⟩ else ⟨[], main⟩

/-- `Two{a, b}` (merge-03, merge-11): two writable views of `roots` and `roots[0]`, rejected; of `roots` and
`others`, accepted; with read-only views, accepted. -/
def aggMain (k : ElemKind) (second : Base) : List RIns :=
  [.ins (bor 1 (pl v)), .ins (bor 2 (pl second [.own])), .agg 3 [(1, k), (2, k)]]
theorem aggregate_rejected : checkR cap (progR [] (aggMain wk v)) (aggMain wk v) = false := by decide +kernel
theorem aggregate_apart_ok : checkR cap (progR [] (aggMain wk w)) (aggMain wk w) = true := by decide +kernel
theorem aggregate_const_ok : checkR cap (progR [] (aggMain ck v)) (aggMain ck v) = true := by decide +kernel

/-- `t[0] = span(roots); t[1] = span(roots[0].children);` (merge-09): the second store is rejected. -/
def storeMain (second : Base) : List RIns :=
  [.ins (bor 1 (pl v)), .ins (bor 2 (pl second [.own])), .agg 3 [(1, wk)], .store 3 wk [(2, wk)]]
theorem store_into_array_rejected : checkR cap (progR [] (storeMain v)) (storeMain v) = false := by decide +kernel
theorem store_apart_ok : checkR cap (progR [] (storeMain w)) (storeMain w) = true := by decide +kernel

/-- `[&s](std::string_view sv) { s.append(...); sv[3]; }(s)` (merge-08): a capture that can write and a call
argument into it, rejected; an argument apart from it, accepted. -/
def lamMain (arg : Base) : List RIns := [.lam 1 [.ref (pl v)] [.ref (pl arg [.own])]]
theorem lambda_capture_and_param_rejected : checkR cap (progR [.ref wk, .ref ck] (lamMain v)) (lamMain v) = false := by
  decide +kernel
theorem lambda_apart_ok : checkR cap (progR [.ref wk, .ref ck] (lamMain w)) (lamMain w) = true := by decide +kernel

/-- `T x(a, b)` (merge-04): a constructor of two writable views of `roots` and `roots[0]`, rejected. -/
def ctorMain (second : Base) : List RIns := [.ins (bor 1 (pl v)), .ins (bor 2 (pl second [.own])), .ctor 3 1 [1, 2]]
theorem ctor_rejected : checkR cap (progR [.ref wk, .ref wk] (ctorMain v)) (ctorMain v) = false := by decide +kernel
theorem ctor_apart_ok : checkR cap (progR [.ref wk, .ref wk] (ctorMain w)) (ctorMain w) = true := by decide +kernel

/-- `push(v, v[0])` with `s [[clang::lifetime_capture_by(out)]]` (capture-by-09): rejected; `push(v, w[0])`
accepted, and then `v` holds the loans of `w[0]`. -/
def capMain (src : Base) : List RIns :=
  [.ins (bor 1 (pl src [.own])), .captureBy 1 [.ref (pl v), heldArg 1] 4 ck [(1, ck)]]
theorem capture_by_overlap_rejected : checkR cap (progR [.ref wk, .ref ck] (capMain v)) (capMain v) = false := by
  decide +kernel
theorem capture_by_apart_ok : checkR cap (progR [.ref wk, .ref ck] (capMain w)) (capMain w) = true := by decide +kernel

end SafeCxx
