-- The compiler's list of recipients, tied to the model: one row per expression kind marked `Merge` in
-- clang/include/clang/Sema/SafeCXXKinds.def, naming the `RIns` constructs it is and the theorems that cover it.
-- check.sh fails if a `Merge` kind has no row here or a row names a kind that is not `Merge`; the names below are
-- resolved when this file builds, so a renamed construct or theorem fails the build.
import SafeCxx.Holes
namespace SafeCxx
open Lean (Name)

structure Row where
  kind : String
  constructs : List Name
  theorems : List Name
  /-- The compiler refuses every borrow this kind could merge, so no recipient forms. -/
  refused : Bool := false

def row (kind : String) (constructs theorems : List Name) (refused : Bool := false) : Row :=
  ⟨kind, constructs, theorems, refused⟩

def recipients : List Row := [
  row "CoroutineBodyStmt" [``RIns.call, ``Ins.suspend] [``recipients_sound, ``call_recv],
  row "UserDefinedLiteral" [``RIns.call] [``recipients_sound, ``call_recv],
  row "BinaryOperator" [``RIns.store]
    [``recipients_sound, ``multi_recv, ``store_recv, ``store_effect, ``store_into_array_rejected],
  row "CallExpr" [``RIns.call, ``RIns.fwd, ``RIns.callback, ``RIns.captureBy]
    [``recipients_sound, ``call_recv, ``fwd_rejects, ``fwd_asConst_bad, ``callback_writable_rejected,
      ``callback_writable_bad, ``capture_by_overlap_rejected],
  row "CXXMemberCallExpr" [``RIns.call, ``RIns.fwd, ``RIns.store]
    [``recipients_sound, ``call_recv, ``fwd_rejects, ``fwd_asConst_bad, ``store_recv],
  row "CXXOperatorCallExpr" [``RIns.call, ``RIns.store, ``RIns.callback]
    [``recipients_sound, ``call_recv, ``store_recv, ``store_into_array_rejected],
  row "CXXConstructExpr" [``RIns.ctor, ``RIns.fwd, ``RIns.agg]
    [``recipients_sound, ``call_recv, ``multi_recv, ``ctor_rejected, ``fwd_rejects, ``fwd_asConst_bad],
  row "CXXTemporaryObjectExpr" [``RIns.ctor] [``recipients_sound, ``call_recv, ``ctor_rejected],
  row "InitListExpr" [``RIns.agg] [``recipients_sound, ``multi_recv, ``aggregate_rejected],
  row "CXXStdInitializerListExpr" [] [] (refused := true),
  row "LambdaExpr" [``RIns.lam]
    [``recipients_sound, ``call_recv, ``alg_step, ``alg_captures_overlap, ``lambda_capture_and_param_rejected]
]

/-- Every row is refused or names at least one construct and one theorem. -/
theorem rows_cover : recipients.all (fun r => r.refused || (!r.constructs.isEmpty && !r.theorems.isEmpty)) = true := by
  decide

end SafeCxx
