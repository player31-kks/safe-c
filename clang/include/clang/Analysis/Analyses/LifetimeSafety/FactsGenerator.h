//===- FactsGenerator.h - Lifetime Facts Generation -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the FactsGenerator, which traverses the AST to generate
// lifetime-relevant facts (such as loan issuance, expiration, origin flow,
// and use) from CFG statements. These facts are used by the dataflow analyses
// to track pointer lifetimes and detect use-after-free errors.
//
//===----------------------------------------------------------------------===//
#ifndef LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTSGENERATOR_H
#define LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTSGENERATOR_H

#include "clang/AST/StmtVisitor.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Facts.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeSafety.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Origins.h"
#include "clang/Analysis/AnalysisDeclContext.h"
#include "clang/Analysis/CFG.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SmallVector.h"

namespace clang::lifetimes::internal {

class FactsGenerator : public ConstStmtVisitor<FactsGenerator> {
  using Base = ConstStmtVisitor<FactsGenerator>;

public:
  FactsGenerator(FactManager &FactMgr, AnalysisDeclContext &AC,
                 const LifetimeSafetyOpts &LSOpts)
      : FactMgr(FactMgr), AC(AC), LSOpts(LSOpts),
        IsCMode(!AC.getASTContext().getLangOpts().CPlusPlus &&
                !AC.getASTContext().getLangOpts().ObjC) {}

  void run();

  void VisitDeclStmt(const DeclStmt *DS);
  void VisitDeclRefExpr(const DeclRefExpr *DRE);
  void VisitCXXConstructExpr(const CXXConstructExpr *CCE);
  void VisitCXXDefaultArgExpr(const CXXDefaultArgExpr *DAE);
  void VisitCXXDefaultInitExpr(const CXXDefaultInitExpr *DIE);
  void VisitCXXMemberCallExpr(const CXXMemberCallExpr *MCE);
  void VisitMemberExpr(const MemberExpr *ME);
  void VisitCallExpr(const CallExpr *CE);
  void VisitCXXNullPtrLiteralExpr(const CXXNullPtrLiteralExpr *N);
  void VisitCastExpr(const CastExpr *CE);
  void VisitUnaryOperator(const UnaryOperator *UO);
  void VisitReturnStmt(const ReturnStmt *RS);
  void VisitBinaryOperator(const BinaryOperator *BO);
  void VisitAbstractConditionalOperator(const AbstractConditionalOperator *CO);
  void VisitCXXOperatorCallExpr(const CXXOperatorCallExpr *OCE);
  void VisitCXXRewrittenBinaryOperator(const CXXRewrittenBinaryOperator *RBO);
  void VisitCXXFunctionalCastExpr(const CXXFunctionalCastExpr *FCE);
  void VisitInitListExpr(const InitListExpr *ILE);
  void VisitCXXStdInitializerListExpr(const CXXStdInitializerListExpr *E);
  void VisitCXXBindTemporaryExpr(const CXXBindTemporaryExpr *BTE);
  void VisitMaterializeTemporaryExpr(const MaterializeTemporaryExpr *MTE);
  void VisitLambdaExpr(const LambdaExpr *LE);
  void VisitArraySubscriptExpr(const ArraySubscriptExpr *ASE);
  void VisitCXXNewExpr(const CXXNewExpr *NE);
  void VisitCXXDeleteExpr(const CXXDeleteExpr *DE);
  void VisitCXXThrowExpr(const CXXThrowExpr *TE);
  void VisitGCCAsmStmt(const GCCAsmStmt *AS);
  void VisitCXXTypeidExpr(const CXXTypeidExpr *TE);
  void VisitStmtExpr(const StmtExpr *SE);
  void VisitBoundsSafetyPointerPromotionExpr(
      const BoundsSafetyPointerPromotionExpr *PPE);
  void VisitTerminatedByToIndexableExpr(const TerminatedByToIndexableExpr *E);
  void VisitTerminatedByFromIndexableExpr(
      const TerminatedByFromIndexableExpr *E);
  void flowThrough(const Expr *E, const Expr *Sub);

private:
  OriginList *getOriginsList(const ValueDecl &D);
  OriginList *getOriginsList(const Expr &E);

  bool hasOrigins(QualType QT) const;
  bool hasOrigins(const Expr *E) const;

  void flow(OriginList *Dst, OriginList *Src, bool Kill,
            const CFGBlock *Block = nullptr);

  /// Safe C++: copies each fact of \p Facts that sets the loans of a value of
  /// a class with several lifetime parameters (its "all" origin) onto the
  /// origin of each parameter, unless it is in ParamExempt: a fact that does
  /// not know which parameter a loan belongs to gives it to all of them.
  void spreadToParamOrigins(llvm::SmallVectorImpl<Fact *> &Facts);
  /// The origin of lifetime parameter \p I in the value whose origin is
  /// \p All; \p All itself for a class with one parameter.
  OriginID paramOrigin(OriginID All, unsigned I) const;
  /// Safe C++: binds the lifetime parameters of a call's result (or the
  /// constructed object) per its [[clang::lifetimes]] contract.
  void bindContractParams(const Expr *Call, const FunctionDecl *FD,
                          OriginList *CallList, unsigned Arg,
                          size_t FirstFact);

  /// Handles assignment for both BinaryOperator and CXXOperatorCallExpr.
  ///
  /// LHSExpr is the destination whose stored loans are replaced by RHSExpr's
  /// loans. TargetExpr is the assignment expression itself; it receives
  /// LHSExpr's origins so chained assignments like `a = b = c` can propagate
  /// through the result of `b = c`.
  /// An assignment written as a call (operator or member syntax). Returns
  /// false if \p Call is an ordinary call for the analysis.
  bool handleAssignmentCall(const CallExpr *Call, const Expr *LHSExpr,
                            const Expr *RHSExpr);
  void handleAssignment(const Expr *TargetExpr, const Expr *LHSExpr,
                        const Expr *RHSExpr);


  void handlePointerArithmetic(const BinaryOperator *BO);

  bool handlePlacementNew(const CXXNewExpr *NE, OriginList *NewList);

  void handleCXXCtorInitializer(const CXXCtorInitializer *CII);
  // A base or delegating initializer flowed into *this, whose borrows must
  // then outlive the constructor (a view class's too).
  bool BaseOrDelegatingEscape = false;

  void handleLifetimeEnds(const CFGLifetimeEnds &LifetimeEnds);
  bool destructorMayUseBorrows(QualType Ty) const;
  void registerDropCheck(const VarDecl *VD);
  void invalidateAtTrustedDestructor(QualType Ty, OriginList *L,
                                     const Expr *At);
  void invalidateAtTrustedDestructor(const VarDecl *VD, SourceLocation Loc);
  void handleTemporaryDtor(const CFGTemporaryDtor &Dtor);

  void handleFullExprCleanup(
      const CFGFullExprCleanup &FullExprCleanup,
      const llvm::SmallPtrSetImpl<const CXXBindTemporaryExpr *> &LaterDtors);

  void handleExitBlock();

  /// Mark all fields of the implicit object as used for an instance method
  /// call, since the callee may access any part of the object.
  void handleImplicitObjectFieldUses(const Expr *Call, const FunctionDecl *FD);

  void handleGSLPointerConstruction(const CXXConstructExpr *CCE);

  /// Detects arguments passed to rvalue reference parameters and creates
  /// MovedOriginFact for them. The MovedLoansAnalysis then uses these facts
  /// to track in a flow-sensitive manner which loans have been moved at each
  /// program point, allowing warnings to distinguish potentially moved storage
  /// from other use-after-free errors.
  void handleMovedArgsInCall(const FunctionDecl *FD,
                             ArrayRef<const Expr *> Args);

  // Handles [[clang::lifetime_capture_by(X)]] annotations on a function call to
  // create flow facts from captured arguments to the capturer
  void handleLifetimeCaptureBy(const FunctionDecl *FD,
                               ArrayRef<const Expr *> Args);

  // Safe C++: out-parameters are another way to return. After a call, what
  // each writable argument holds also borrows from the call's other
  // arguments.
  void handleSafeCXXOutParamFlow(const FunctionDecl *FD,
                                 ArrayRef<const Expr *> Args);

  /// Checks if a call-like expression creates a borrow by passing a value to a
  /// reference parameter, creating an IssueFact if it does.
  /// \param IsGslConstruction True if this is a GSL construction where all
  ///   argument origins should flow to the returned origin.
  void handleFunctionCall(const Expr *Call, bool IsGslConstruction = false);
  bool handleSafeCXXTrustedCall(const Expr *Call, const FunctionDecl *FD,
                                ArrayRef<const Expr *> Args,
                                OriginList *CallList);
  OriginList *getSafeCXXTrustedTarget(const Expr *E);

  // Handles calls that allocate memory (e.g. functions annotated with
  // `ownership_returns`): the call result is a fresh allocation, so a new
  // loan is issued for it.
  void handleAllocatingCall(const Expr *Call, const FunctionDecl *FD);

  // Handles calls that free memory (e.g. functions annotated with
  // `ownership_takes`): the freed arguments' origins are invalidated.
  void handleFreeingCall(const Expr *Call, const FunctionDecl *FD,
                         ArrayRef<const Expr *> Args);

  // Detect methods that invalidate iterators/references/pointees.
  // For instance methods, Args[0] is the implicit 'this' pointer.
  void handleSafeCXXCallArgs(const Expr *Call, const FunctionDecl *FD,
                             ArrayRef<const Expr *> Args);
  /// Safe C++: a call into the standard library that puts views into a
  /// container of views (push_back, emplace, operator=, a constructor) adds
  /// their borrows to the container's; one that takes a view out (value(),
  /// v[i], an iterator) gives the result the container's. Replace runs
  /// before the call's uses (operator=, clear and reset drop the old
  /// borrows), Check right after Replace (the multi-borrow entry check,
  /// before any of the call's flows), Add after the uses, Result once the
  /// result has its origins.
  enum class ViewContainerStep { Replace, Check, Add, Result };
  /// Safe C++: one borrow entering a multi-borrow value (see
  /// checkMultiBorrowEntry): its origin, where it comes from, and how.
  struct MultiBorrowSource {
    OriginID OID;
    const Expr *E;
    SafeCXXCallFact::ViewEntry K;
  };
  /// Safe C++: the one check for a borrow added to a multi-borrow value
  /// (holdsSeveralWritableOwningViews). Must come before the flows that add
  /// the sources to \p Target (null for a value being built), so the check
  /// sees only what Target held before.
  void checkMultiBorrowEntry(const Expr *At, OriginList *Target,
                             ArrayRef<MultiBorrowSource> Sources);
  /// Safe C++: ends every borrow of a container of views (a reference to it,
  /// or into it) when \p Change gives it new borrows.
  void invalidateViewContainer(const Expr *Container, const Expr *Change);
  /// Safe C++: ties the result of a call to a span or iterator argument over
  /// views of type \p E. False if the argument does not have that shape.
  bool flowFromElementView(const Expr *Call, OriginList *CallList,
                           OriginList *ArgList, QualType E, bool Interior,
                           bool AnyDepth, bool Kill);
  void handleSafeCXXViewContainerCall(const Expr *Call, const FunctionDecl *FD,
                                      ArrayRef<const Expr *> Args,
                                      ViewContainerStep Step);
  void handleInvalidatingCall(const Expr *Call, const FunctionDecl *FD,
                              ArrayRef<const Expr *> Args);

  // Detect explicit destructor calls/`std::destroy_at`
  void handleDestructiveCall(const Expr *Call, const FunctionDecl *FD,
                             ArrayRef<const Expr *> Args);

  template <typename Destination, typename Source>
  void flowOrigin(const Destination &D, const Source &S) {
    flow(getOriginsList(D), getOriginsList(S), /*Kill=*/false);
  }

  template <typename Destination, typename Source>
  void killAndFlowOrigin(const Destination &D, const Source &S) {
    flow(getOriginsList(D), getOriginsList(S), /*Kill=*/true);
  }

  /// Checks if the expression is a `void("__lifetime_test_point_...")` cast.
  /// If so, creates a `TestPointFact` and returns true.
  bool handleTestPoint(const CXXFunctionalCastExpr *FCE);

  /// Whether \p List's outer origin names a declaration's storage outright, so
  /// it can never hold an expired loan (see Origin::NamesDeclStorage).
  bool namesDeclStorage(const OriginList *List) const;

  /// Returns the origins of the value \p E evaluates to, recording the read of
  /// a glvalue. Callers that write to \p E peel the outer origin themselves.
  ///
  /// Example: For `View& v`, returns the origin of what v points to, not v's
  /// storage.
  OriginList *readValue(const Expr *E);

  /// Records an access (read or write) of the storage \p E designates, or that
  /// a prvalue pointer \p E points to.
  void handleAccess(const Expr *E);

  /// Records that \p E's value is handed to opaque code, which may dereference
  /// it to any depth.
  void handleUse(const Expr *E);

  bool escapesViaReturn(OriginID OID) const;

  llvm::SmallVector<Fact *> issuePlaceholderLoans();
  void issueFieldPlaceholderLoans(const CXXRecordDecl *ClassDef,
                                  llvm::SmallVectorImpl<Fact *> &Facts);
  FactManager &FactMgr;
  AnalysisDeclContext &AC;
  const LifetimeSafetyOpts &LSOpts;
  llvm::SmallVector<Fact *> CurrentBlockFacts;
  // Collect origins that escape the function in this block (OriginEscapesFact),
  // appended at the end of CurrentBlockFacts to ensure they appear after
  // ExpireFact entries.
  llvm::SmallVector<Fact *> EscapesInCurrentBlock;
  // Safe C++: the begin()/end() calls range-for statements make on their
  // range, when both are isSafeCXXRangeForAccessor. They do not invalidate the
  // range (each other's iterators); calls in the loop body still do.
  llvm::SmallPtrSet<const Expr *, 4> RangeForAccessorCalls;
  // Safe C++: the begin and loop-variable statements of range-for loops that
  // visit a distinct element each pass (trackLoopElements).
  llvm::DenseMap<const DeclStmt *, const CXXForRangeStmt *> LoopElementStmts;
  void trackLoopElements(const CXXForRangeStmt &S);
  void addAlgorithmCaptures(const LambdaExpr *LE,
                            llvm::SmallVectorImpl<SafeCXXCallFact::Arg> &Out);
  // Facts that set the "all" origin of a value with several lifetime
  // parameters and already set the parameters' own origins.
  llvm::DenseSet<const Fact *> ParamExempt;
  // Lifetime-extended temporaries, keyed by the variable they expire with.
  llvm::DenseMap<const ValueDecl *,
                 llvm::SmallVector<const MaterializeTemporaryExpr *, 1>>
      ExtendedTemporaries;
  // Full-expression temporaries whose storage ends after their destructor,
  // which comes later in the CFG than the full-expression's cleanup.
  llvm::DenseMap<const CXXBindTemporaryExpr *,
                 std::pair<const MaterializeTemporaryExpr *, SourceLocation>>
      ExpireAtDtor;
  // Full-expression temporaries given to code that may add to what they
  // borrow after construction (Tag(a).set(s)), by the object they are
  // materialized as, whose origins receive those borrows.
  llvm::DenseMap<const CXXBindTemporaryExpr *, const MaterializeTemporaryExpr *>
      ChangedTemporaries;
  // The origin lists of the fields of a class and its bases, for
  // handleImplicitObjectFieldUses.
  llvm::DenseMap<const CXXRecordDecl *, llvm::SmallVector<OriginList *>>
      ImplicitObjectFieldLists;
  const CFGBlock *CurrentBlock;
  bool IsCMode = false;
};

} // namespace clang::lifetimes::internal

#endif // LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTSGENERATOR_H
