-- Safe C++ borrow rules over `if` and loops: the join and the loop fixpoint reject the bug patterns that need
-- them, accept their safe neighbours, and checking a loop body once (no fixpoint) is unsound.
import SafeCxx.Holes
namespace SafeCxx

open Ins

/-- A program whose every function has the body `body`. -/
def prog1 (body : List PIns) : Prog := fun _ => ⟨[], body⟩

/-! ## `if`: the join -/

/-- `int* r; if (c) r = &v[0]; else r = &w[0]; v.push_back(1); *r;`: after the `if`, `r` may point into `v`. -/
def ifBody (m : Base) : List PIns :=
  [.br [.ins (bor 0 (pl v [.own]))] [.ins (bor 0 (pl w [.own]))], .ins (modify (pl m)), .ins (use 0)]

theorem if_join_rejects : checkP cap (prog1 []) (ifBody v) = false := by decide +kernel
theorem if_join_rejects_else : checkP cap (prog1 []) (ifBody w) = false := by decide +kernel
/-- `x.push_back(1)` instead: neither branch borrowed `x`. -/
theorem if_join_other : checkP cap (prog1 []) (ifBody x) = true := by decide +kernel

/-- `int& r = v[0]; if (c) v.push_back(1); *r;`: a loan ended on one path is ended. -/
theorem if_kill_one_path : checkP cap (prog1 [])
    [.ins (bor 0 (pl v [.own])), .br [.ins (modify (pl v))] [], .ins (use 0)] = false := by decide +kernel

/-! ## Loops: the fixpoint -/

/-- `int& r = v[0]; while (c) { *r; v.push_back(1); }`: the second pass reads `r` after the push. -/
def loopBody : List PIns := [.ins (use 0), .ins (modify (pl v))]
def loopMain : List PIns := [.ins (bor 0 (pl v [.own])), .loop loopBody]

theorem loop_fix_rejects : checkP cap (prog1 []) loopMain = false := by decide +kernel

/-- Checking the body once from the loop's entry state accepts it. -/
theorem loop_one_pass_accepts : checkP cap (prog1 []) [.ins (bor 0 (pl v [.own])), .ins (use 0), .ins (modify (pl v))] = true := by
  decide +kernel

/-- And a run of the loop, two passes, reads freed memory: the fixpoint is what rejects it. -/
theorem loop_bad : PBad (prog1 []) Fr.entry (CSt.init h0) loopMain := by
  refine .ins (.bor (cs := [(v, [.elem 0])]) (.place (.own 0 .nil))) ?_
  refine .loopNext (.ins .use (.ins (.modify (cs := [(v, [])]) (b := v) (p := []) (.place .nil)
    (List.mem_singleton.2 rfl) ⟨rfl, bump_write ⟨[], 0, [], rfl⟩, fun h => by cases h⟩) .nil)) ?_
  exact .loopIn (.use (x := (v, [.elem 0], 0)) (List.mem_singleton.2 rfl) (Or.inr (bump_moved v [.fld 0, .elem 0])))

/-- `while (c) { int& r = v[0]; *r; v.push_back(1); }`: `r` is borrowed again each pass. -/
def loopRebind : List PIns := [.loop [.ins (bor 0 (pl v [.own])), .ins (use 0), .ins (modify (pl v))]]

theorem loop_rebind_ok : checkP cap (prog1 loopRebind) loopRebind = true := by decide +kernel

theorem loop_rebind_safe (f : Nat) (G : Heap) : ¬ PBad (prog1 loopRebind) Fr.entry (CSt.init G) loopRebind :=
  program_sound (P := prog1 loopRebind) (fun _ => loop_rebind_ok) f G

/-- `int* p; while (c) { int x; p = &x; *p; }`: `x` has a new lifetime each pass. Accepted; using `p` after the
loop is rejected (`x`'s last lifetime ended). -/
def loopLocal (after : List PIns) : List PIns :=
  .loop [.ins (enterScope x), .ins (bor 0 (pl x)), .ins (use 0), .ins (endScope x)] :: after

theorem loop_local_ok : checkP cap (prog1 []) (loopLocal []) = true := by decide +kernel
theorem loop_local_escape : checkP cap (prog1 []) (loopLocal [.ins (use 0)]) = false := by decide +kernel

/-- A borrow that grows each pass (`p = &p->next`, here `r = r.f`): the loans reach the depth cap and the
fixpoint is found. A change to `v` after the loop then ends `r`. -/
theorem loop_grow_ok : checkP cap (prog1 [])
    [.ins (bor 0 (pl v)), .loop [.ins (bor 0 ⟨.held 0, [.fld fV]⟩)], .ins (use 0)] = true := by decide +kernel
theorem loop_grow_kill : checkP cap (prog1 [])
    [.ins (bor 0 (pl v)), .loop [.ins (bor 0 ⟨.held 0, [.fld fV, .own]⟩)], .ins (modify (pl v)), .ins (use 0)] = false := by
  decide +kernel


/-! ## Indirect calls -/

def intK : ElemKind := ⟨true, false⟩

/-- `void (*fp)(int&, int&) = add; fp(x, x);`: the parameters own nothing, so a write through one moves nothing,
and the compiler accepts the call. So does the model, whatever function `fp` holds. -/
theorem fp_ints_ok : checkP cap (prog1 []) [.icall [.ref intK, .ref intK] [.ref (pl x), .ref (pl x)]] = true := by
  decide +kernel

/-- `b.push(v, v[0])` through `virtual void push(std::vector<int>&, int&)`: rejected from the signature. -/
theorem virtual_overlap : checkP cap (prog1 [])
    [.icall [.ref ElemKind.top, .ref intK] [.ref (pl v), .ref (pl v [.own])]] = false := by decide +kernel

/-- `int& r = v[0]; f(v); r;` with `std::function<void(std::vector<int>&)> f`: the call may change `v`. -/
theorem function_kills : checkP cap (prog1 [])
    [.ins (bor 0 (pl v [.own])), .icall [.ref ElemKind.top] [.ref (pl v)], .ins (use 0)] = false := by decide +kernel


/-! ## Returned borrows -/

/-- `int& first(std::vector<int>& v) { return v[0]; }` passes; `int& local() { int x; return x; }` does not. -/
def firstFn : Fn := ⟨[.ref ElemKind.top], [.ins (bor retB (pl (.param 0) [.own]))]⟩
theorem first_ok : checkFn cap (prog1 []) firstFn = true := by decide +kernel
theorem local_rejected : checkFn cap (prog1 []) ⟨[], [.ins (bor retB (pl x)), .ins (endScope x)]⟩ = false := by
  decide +kernel

def progFirst (m : Base) : Prog := fun f => if f = 1 then firstFn else
  ⟨[], [.callR 0 1 [.ref (pl v)], .ins (modify (pl m)), .ins (use 0)]⟩

/-- `int& r = first(v); v.push_back(1); r;` is rejected; `w.push_back(1)` instead is accepted, and no run is bad. -/
theorem first_then_push : checkFn cap (progFirst v) (progFirst v 0) = false := by decide +kernel
theorem first_other_ok (f : Nat) : checkFn cap (progFirst w) (progFirst w f) = true := by
  unfold progFirst; split
  · exact first_ok
  · decide +kernel

theorem first_other_safe (f : Nat) (G : Heap) : ¬ PBad (progFirst w) Fr.entry (CSt.init G) (progFirst w f).body :=
  program_sound_ret first_other_ok f G

end SafeCxx
