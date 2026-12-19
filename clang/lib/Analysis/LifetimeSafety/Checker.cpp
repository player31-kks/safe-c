//===- Checker.cpp - C++ Lifetime Safety Checker ----------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file implements the LifetimeChecker, which detects use-after-free
// errors by checking if live origins hold loans that have expired.
//
//===----------------------------------------------------------------------===//

#include "clang/Analysis/Analyses/LifetimeSafety/Checker.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ParentMap.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Facts.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeAnnotations.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LiveOrigins.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LoanPropagation.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Loans.h"
#include "clang/Analysis/Analyses/PostOrderCFGView.h"
#include "clang/Analysis/AnalysisDeclContext.h"
#include "clang/Basic/SourceLocation.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/TimeProfiler.h"
#include <optional>
#include <set>
#include <tuple>

namespace clang::lifetimes::internal {

static bool causingFactDominatesExpiry(LivenessKind K) {
  switch (K) {
  case LivenessKind::Must:
    return true;
  case LivenessKind::Maybe:
  case LivenessKind::Dead:
    return false;
  }
  llvm_unreachable("unknown liveness kind");
}

namespace {

/// Struct to store the complete context for a potential lifetime violation.
struct PendingWarning {
  SourceLocation ExpiryLoc; // Where the loan expired.
  llvm::PointerUnion<const UseFact *, const OriginEscapesFact *> CausingFact;
  const Expr *InvalidatedByExpr;
  bool CausingFactDominatesExpiry;
  // Safe C++: ended at the entry of a catch handler (see takenInsideTry).
  bool EndedByHandler = false;
};

using AnnotationTarget =
    llvm::PointerUnion<const ParmVarDecl *, const CXXMethodDecl *>;
using EscapingTarget = LifetimeSafetySemaHelper::EscapingTarget;

// Safe C++: an access path with its base made comparable. Inside a method an
// implicit member `v` borrows from a placeholder for the field, and `*this`
// from a placeholder for `this`; both are written as `this` plus elements.
struct SafeCXXPath {
  const void *Base;
  llvm::SmallVector<PathElement, 4> Elems;
};
static SafeCXXPath safeCXXPath(const AccessPath &P) {
  static const char ThisKey = 0;
  SafeCXXPath R;
  if (const PlaceholderBase *PB = P.getAsPlaceholderBase()) {
    if (const FieldDecl *FD = PB->getFieldDecl()) {
      R.Base = &ThisKey;
      R.Elems.push_back(PathElement::getField(*FD));
    } else if (PB->getImplicitThisParent()) {
      R.Base = &ThisKey;
    } else {
      R.Base = PB;
    }
  } else if (const ValueDecl *VD = P.getAsValueDecl()) {
    R.Base = VD;
  } else if (const Expr *E = P.getAsMaterializeTemporaryExpr()) {
    R.Base = E;
  } else {
    R.Base = P.getAsAllocation();
  }
  R.Elems.append(P.getElements().begin(), P.getElements().end());
  return R;
}
// Whether two paths may name overlapping memory: '*' may be any part. A
// range-for's element this pass ([L]) and in an earlier pass ([L']) are
// apart; [L] is one element, so two equal [L] steps go on.
static bool safeCXXMayOverlap(const SafeCXXPath &A, const SafeCXXPath &B) {
  if (A.Base != B.Base)
    return false;
  for (unsigned I = 0; I < std::min(A.Elems.size(), B.Elems.size()); ++I) {
    if (A.Elems[I].isApartFrom(B.Elems[I]))
      return false;
    if (A.Elems[I].isLoopElement() && A.Elems[I] == B.Elems[I] &&
        A.Elems[I].namesOnePlace())
      continue;
    if (A.Elems[I].isInterior() || B.Elems[I].isInterior())
      return true;
    if (A.Elems[I] != B.Elems[I])
      return false;
  }
  return true;
}
static bool safeCXXIsPrefix(const SafeCXXPath &A, const SafeCXXPath &B,
                            bool Strict) {
  if (A.Base != B.Base || A.Elems.size() > B.Elems.size() ||
      (Strict && A.Elems.size() == B.Elems.size()))
    return false;
  return std::equal(A.Elems.begin(), A.Elems.end(), B.Elems.begin(),
                    [](const PathElement &X, const PathElement &Y) {
                      return X == Y && (X.namesOnePlace() || X.isAnyDepth());
                    });
}
// Whether a change to the object at P can invalidate a borrow at Q: Q may
// overlap P and goes inside something ('*') past where they agree.
static bool safeCXXInvalidates(const SafeCXXPath &P, const SafeCXXPath &Q,
                               bool QSaturated) {
  if (!safeCXXMayOverlap(P, Q))
    return false;
  if (QSaturated)
    return true;
  unsigned K = 0;
  // Equal '**' steps may still be different depths, so they end the run.
  // Element steps ('*', [L], [L']) that may be the same element go on: if
  // they are different elements, the change does not reach Q at all.
  while (K < P.Elems.size() && K < Q.Elems.size() &&
         P.Elems[K].mayMatch(Q.Elems[K]) && !P.Elems[K].isAnyDepth())
    ++K;
  for (unsigned I = K; I < Q.Elems.size(); ++I)
    if (Q.Elems[I].isInterior())
      return true;
  return false;
}

class LifetimeChecker {
private:
  llvm::DenseMap<LoanID, PendingWarning> FinalWarningsMap;
  llvm::DenseMap<AnnotationTarget, EscapingTarget> AnnotationWarningsMap;
  llvm::DenseMap<const ParmVarDecl *, EscapingTarget> NoescapeWarningsMap;
  llvm::DenseMap<const FieldDecl *, const Expr *> FieldOriginEscapesMap;
  struct CaptureByViolation {
    /// The first written [[clang::lifetime_capture_by]] attribute.
    const LifetimeCaptureByAttr *Attr;
    /// The field, global or parameter it is captured by, if known.
    const ValueDecl *CapturedBy;
  };
  /// Parameters captured by an entity their written
  /// [[clang::lifetime_capture_by]] attributes do not name, keyed by the
  /// parameter and the capturer index.
  llvm::MapVector<std::pair<const ParmVarDecl *, int>, CaptureByViolation>
      CaptureByViolations;
  llvm::DenseSet<const Decl *> VerifiedLiftimeboundEscapes;
  // Parameters whose borrow reaches a return, moved or not.
  llvm::SmallPtrSet<const ParmVarDecl *, 4> ReturnedParams;
  // A return of a view class method under safeCXXResultBorrowsViewTargets
  // that borrows the object itself.
  const Expr *ViewSelfReturn = nullptr;
  // Where the storage of a view passed by reference escapes, when the caller
  // keeps only what the view points into.
  SourceLocation ViewParamStorageEscape;
  /// Parameters (or targets) already reported as storing what a
  /// [[clang::lifetime_capture_by]] target may not hold.
  llvm::SmallVector<SourceLocation, 2> CaptureTargetStores;
  SourceLocation ViewSelfField;
  // Where a body stores or returns a borrow its [[clang::lifetimes]]
  // contract does not bind there.
  SourceLocation ContractFieldStore, ContractReturn;
  const LoanPropagationAnalysis &LoanPropagation;
  const MovedLoansAnalysis &MovedLoans;
  const LiveOriginsAnalysis &LiveOrigins;
  FactManager &FactMgr;
  LifetimeSafetySemaHelper *SemaHelper;
  ASTContext &AST;
  const CFG *Cfg;
  const Decl *FD;
  AnalysisDeclContext &ADC;
  const LifetimeSafetyOpts &LSOpts;

  static SourceLocation
  GetFactLoc(llvm::PointerUnion<const UseFact *, const OriginEscapesFact *> F) {
    if (const auto *UF = dyn_cast<const UseFact *>(F))
      return UF->getUseExpr()->getExprLoc();
    if (const auto *OEF = dyn_cast<const OriginEscapesFact *>(F)) {
      if (auto *ReturnEsc = dyn_cast<ReturnEscapeFact>(OEF))
        return ReturnEsc->getReturnExpr()->getExprLoc();
      if (auto *FieldEsc = dyn_cast<FieldEscapeFact>(OEF))
        return FieldEsc->getFieldDecl()->getLocation();
      if (auto *ParamEsc = dyn_cast<ParamEscapeFact>(OEF))
        return ParamEsc->getParam()->getLocation();
    }
    llvm_unreachable("unhandled causing fact in PointerUnion");
  }

public:
  LifetimeChecker(const LoanPropagationAnalysis &LoanPropagation,
                  const MovedLoansAnalysis &MovedLoans,
                  const LiveOriginsAnalysis &LiveOrigins, FactManager &FM,
                  AnalysisDeclContext &ADC,
                  LifetimeSafetySemaHelper *SemaHelper,
                  const LifetimeSafetyOpts &LSOpts)
      : LoanPropagation(LoanPropagation), MovedLoans(MovedLoans),
        LiveOrigins(LiveOrigins), FactMgr(FM), SemaHelper(SemaHelper),
        AST(ADC.getASTContext()), Cfg(ADC.getCFG()), FD(ADC.getDecl()),
        ADC(ADC), LSOpts(LSOpts) {
    for (const CFGBlock *B : *ADC.getAnalysis<PostOrderCFGView>())
      for (const Fact *F : FactMgr.getFacts(B))
        if (const auto *EF = F->getAs<ExpireFact>())
          checkExpiry(EF);
        else if (const auto *IOF = F->getAs<InvalidateOriginFact>())
          checkInvalidation(IOF);
        else if (const auto *SCF = F->getAs<SafeCXXCallFact>())
          checkSafeCXXCall(SCF);
        else if (const auto *OEF = F->getAs<OriginEscapesFact>())
          checkAnnotations(OEF);
    if (!FactMgr.getDropCheckOrigins().empty())
      for (const CFGBlock *B : *ADC.getAnalysis<PostOrderCFGView>())
        for (const Fact *F : FactMgr.getFacts(B))
          checkDropOrder(F);
    issuePendingWarnings();
    if (ViewSelfReturn && SemaHelper)
      SemaHelper->reportSafeCXXCall(ViewSelfReturn, 4);
    if (ViewParamStorageEscape.isValid() && SemaHelper)
      SemaHelper->reportSafeCXXAt(ViewParamStorageEscape, 5);
    if (ViewSelfField.isValid() && SemaHelper)
      SemaHelper->reportSafeCXXAt(ViewSelfField, 6);
    if (ContractFieldStore.isValid() && SemaHelper)
      SemaHelper->reportSafeCXXAt(ContractFieldStore, 7);
    if (ContractReturn.isValid() && SemaHelper)
      SemaHelper->reportSafeCXXAt(ContractReturn, 8);
    inferSafeCXXReturnContract();
    suggestAnnotations();
    if (LSOpts.CheckFieldOriginEscape)
      reportFieldOriginEscapes();
    if (LSOpts.CheckNoescapeViolations)
      reportNoescapeViolations();
    if (LSOpts.CheckLifetimeboundViolations)
      reportLifetimeboundViolations();
    if (LSOpts.CheckCaptureByViolations)
      reportCaptureByViolations();
    if (LSOpts.CheckMisplacedLifetimebound)
      reportMisplacedLifetimebound();
    if (LSOpts.CheckInapplicableLifetimebound)
      reportInapplicableLifetimebound();
    //  Annotation inference is currently guarded by a frontend flag. In the
    //  future, this might be replaced by a design that differentiates between
    //  explicit and inferred findings with separate warning groups.
    if (AST.getLangOpts().EnableLifetimeSafetyInference)
      inferAnnotations();
  }

  /// Checks if an escaping origin holds a placeholder loan, indicating a
  /// missing [[clang::lifetimebound]] annotation, or a violation of
  /// [[clang::noescape]] or [[clang::lifetime_capture_by]].
  void checkAnnotations(const OriginEscapesFact *OEF) {
    OriginID EscapedOID = OEF->getEscapedOriginID();
    LoanSet EscapedLoans = LoanPropagation.getLoans(EscapedOID, OEF);
    if (AST.getLangOpts().SafeCXX)
      checkLifetimeContract(*OEF, EscapedLoans);
    auto CheckParam = [&](const ParmVarDecl *PVD, bool IsMoved,
                          bool Targets) {
      if (isa<ReturnEscapeFact>(OEF))
        ReturnedParams.insert(PVD);
      // A parameter's own placeholder loan sits on its outermost origin: for a
      // reference to a view, the view object itself. Its P.** loan is what the
      // view points into, which callers that peel keep alive.
      if (!Targets && callerKeepsOnlyViewTargets(*PVD, *OEF)) {
        if (ViewParamStorageEscape.isInvalid())
          ViewParamStorageEscape = escapeLoc(*OEF);
        return;
      }
      // NoEscape param should not escape.
      if (PVD->hasAttr<NoEscapeAttr>()) {
        if (auto *ReturnEsc = dyn_cast<ReturnEscapeFact>(OEF))
          NoescapeWarningsMap.try_emplace(PVD, ReturnEsc->getReturnExpr());
        if (auto *FieldEsc = dyn_cast<FieldEscapeFact>(OEF))
          NoescapeWarningsMap.try_emplace(PVD, FieldEsc->getFieldDecl());
        if (auto *GlobalEsc = dyn_cast<GlobalEscapeFact>(OEF))
          NoescapeWarningsMap.try_emplace(PVD, GlobalEsc->getGlobal());
        if (isa<ThisEscapeFact>(OEF))
          NoescapeWarningsMap.try_emplace(PVD, cast<CXXMethodDecl>(FD));
        return;
      }
      // Skip annotation suggestion for moved loans, as ownership transfer
      // obscures the lifetime relationship (e.g., shared_ptr from unique_ptr).
      if (IsMoved)
        return;
      if (LSOpts.CheckCaptureByViolations)
        checkCaptureBy(*PVD, *OEF);
      if (paramIsLifetimeBound(*PVD)) {
        // Track that this lifetimebound parameter correctly escapes
        // (via return, or into the object in a constructor).
        if (isa<ReturnEscapeFact>(OEF) ||
            (isa<FieldEscapeFact, ThisEscapeFact>(OEF) &&
             isa<CXXConstructorDecl>(FD)))
          VerifiedLiftimeboundEscapes.insert(PVD);
      } else {
        // Otherwise, suggest lifetimebound for parameter escaping through
        // return or a field in constructor.
        if (auto *ReturnEsc = dyn_cast<ReturnEscapeFact>(OEF))
          AnnotationWarningsMap.try_emplace(PVD, ReturnEsc->getReturnExpr());
        else if (auto *FieldEsc = dyn_cast<FieldEscapeFact>(OEF);
                 FieldEsc && isa<CXXConstructorDecl>(FD)) {
          // Disable inference for pointers being captured by an owner type,
          // as owners typically consume these pointers rather than borrow them.
          if (!isOwnerPtrCtor(dyn_cast<CXXConstructorDecl>(FD), PVD))
            AnnotationWarningsMap.try_emplace(PVD, FieldEsc->getFieldDecl());
        }
      }
      // TODO: Suggest lifetime_capture_by_this for parameter escaping to a
      // field!
    };
    auto CheckImplicitThis = [&](const CXXMethodDecl *MD) {
      // A view class's fields are taken to borrow only from outside the
      // object (copies and returns carry them), so one may not point into
      // the object itself.
      if (isa<FieldEscapeFact>(OEF) && AST.getLangOpts().SafeCXX &&
          isGslPointerType(AST.getCanonicalTagType(MD->getParent()))) {
        if (ViewSelfField.isInvalid())
          ViewSelfField = escapeLoc(*OEF);
        return;
      }
      if (auto *ReturnEsc = dyn_cast<ReturnEscapeFact>(OEF)) {
        // Callers take the result to carry only what the object borrows.
        if (safeCXXResultBorrowsViewTargets(MD)) {
          if (!ViewSelfReturn)
            ViewSelfReturn = ReturnEsc->getReturnExpr();
        } else if (implicitObjectParamIsLifetimeBound(MD))
          VerifiedLiftimeboundEscapes.insert(MD);
        else
          AnnotationWarningsMap.try_emplace(MD, ReturnEsc->getReturnExpr());
      }
    };
    // Identifies methods whose return value derives from a field's origin
    // rather than *this, e.g., Span::data() or Vector::data().
    auto CheckField = [&](const FieldDecl *Field) {
      if (!LSOpts.CheckFieldOriginEscape)
        return;
      // Lifetimebound marks the field as owned by *this (e.g., Vector::data()).
      const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      if (MD && implicitObjectParamIsLifetimeBound(MD))
        return;
      // A [[clang::lifetimes]] contract says which fields it may return;
      // checkLifetimeContract holds the body to it.
      if (MD && getLifetimeContract(MD))
        return;
      if (auto *ReturnEsc = dyn_cast<ReturnEscapeFact>(OEF)) {
        // Ignore field loans in inner origins, e.g., returning a reference to
        // a view field borrows *this.
        if (OriginList *RetList = FactMgr.getOriginMgr().getOrCreateList(
                ReturnEsc->getReturnExpr());
            RetList && RetList->getOuterOriginID() == EscapedOID)
          FieldOriginEscapesMap.try_emplace(Field, ReturnEsc->getReturnExpr());
      }
    };
    // Safe C++: a [[clang::lifetime_capture_by]] target is Rust's
    // `'s: 'out`. Callers take it to borrow only the arguments that name it
    // (handleSafeCXXOutParamFlow), so it may hold only borrows of those, of
    // itself, or of statics. A local's borrow is refused as for any escape.
    const auto *Fn = dyn_cast<FunctionDecl>(FD);
    const ParmVarDecl *Target = nullptr;
    if (const auto *PE = dyn_cast<ParamEscapeFact>(OEF);
        PE && Fn && AST.getLangOpts().SafeCXX &&
        isCaptureByTarget(Fn, PE->getParam()))
      Target = PE->getParam();
    auto MovedAtEscape = MovedLoans.getMovedLoans(OEF);
    for (LoanID LID : EscapedLoans) {
      const Loan *L = FactMgr.getLoanMgr().getLoan(LID);
      const PlaceholderBase *PB = L->getAccessPath().getAsPlaceholderBase();
      if (!PB)
        continue;
      if (Target) {
        const ParmVarDecl *From = PB->getParmVarDecl();
        if (!From || (From != Target && !capturesInto(Fn, From, Target))) {
          SourceLocation Loc =
              From ? From->getLocation() : Target->getLocation();
          if (SemaHelper && !llvm::is_contained(CaptureTargetStores, Loc)) {
            CaptureTargetStores.push_back(Loc);
            SemaHelper->reportSafeCXXAt(Loc, 12);
          }
        }
        continue;
      }
      if (const auto *PVD = PB->getParmVarDecl())
        CheckParam(PVD, /*IsMoved=*/MovedAtEscape.lookup(LID),
                   /*Targets=*/FactMgr.getLoanMgr().isParamTargetsLoan(LID));
      else if (const auto *MD = PB->getImplicitThisParent()) {
        // $this.** in a view class's method is what the view borrows.
        if (!FactMgr.getLoanMgr().isThisTargetsLoan(LID))
          CheckImplicitThis(MD);
      } else if (const auto *Field = PB->getFieldDecl())
        CheckField(Field);
    }
  }

  /// Safe C++: a body is checked against its [[clang::lifetimes]] contract.
  /// A constructor may store into a [[clang::lifetime(p)]] field only what a
  /// parameter bound to p borrows; a function may return, as lifetime
  /// parameter p of its result, only what a source bound to p borrows (any
  /// bound source for the result as a whole).
  void checkLifetimeContract(const OriginEscapesFact &OEF,
                             const LoanSet &Loans) {
    const auto *Fn = dyn_cast<FunctionDecl>(FD);
    auto Contract = getLifetimeContract(Fn);
    if (!Contract)
      return;
    const auto *FieldEsc = dyn_cast<FieldEscapeFact>(&OEF);
    std::optional<unsigned> Target;
    if (FieldEsc) {
      if (!isa<CXXConstructorDecl>(Fn))
        return;
      Target = getFieldLifetimeParam(FieldEsc->getFieldDecl());
      if (!Target)
        return;
    } else if (isa<ReturnEscapeFact>(&OEF)) {
      Target =
          FactMgr.getOriginMgr().getParamIndexOf(OEF.getEscapedOriginID());
    } else {
      return;
    }
    auto Binds = [&](const LifetimeBinding &B) {
      return !Target || bindsLifetimeParam(B, *Target);
    };
    for (LoanID LID : Loans) {
      const PlaceholderBase *PB =
          FactMgr.getLoanMgr().getLoan(LID)->getAccessPath().getAsPlaceholderBase();
      if (!PB)
        continue;
      bool Bound;
      if (const ParmVarDecl *PVD = PB->getParmVarDecl()) {
        Bound = llvm::any_of(*Contract, [&](const LifetimeBinding &B) {
          return B.Kind == LifetimeBinding::Param &&
                 B.Index == PVD->getFunctionScopeIndex() && Binds(B);
        });
      } else if (const FieldDecl *F = PB->getFieldDecl()) {
        std::optional<unsigned> C = getFieldLifetimeParam(F);
        if (!C)
          continue;
        Bound = llvm::any_of(*Contract, [&](const LifetimeBinding &B) {
          return ((B.Kind == LifetimeBinding::ClassParam && B.Index == *C) ||
                  B.Kind == LifetimeBinding::This) &&
                 Binds(B);
        });
      } else {
        continue;
      }
      if (Bound)
        continue;
      SourceLocation &Loc = FieldEsc ? ContractFieldStore : ContractReturn;
      if (Loc.isInvalid())
        Loc = escapeLoc(OEF);
    }
  }

  /// Safe C++: whether a caller passing a view or view class by reference as
  /// \p PVD keeps alive only what the view points into, not the view object.
  /// FactsGenerator::handleFunctionCall peels such an argument when the
  /// result has one level of borrow (sv.substr, a Pos or a const T&), and
  /// for a view class constructor. The escape must then not be the view
  /// object's own storage.
  bool callerKeepsOnlyViewTargets(const ParmVarDecl &PVD,
                                  const OriginEscapesFact &OEF) const {
    QualType T = PVD.getType();
    const auto *Fn = dyn_cast<FunctionDecl>(FD);
    if (!AST.getLangOpts().SafeCXX || !Fn || !T->isReferenceType() ||
        PVD.getDeclContext() != Fn)
      return false;
    QualType Pointee = T.getNonReferenceType();
    if (isa<FieldEscapeFact>(&OEF)) {
      const auto *Ctor = dyn_cast<CXXConstructorDecl>(Fn);
      return Ctor &&
             isGslPointerType(AST.getCanonicalTagType(Ctor->getParent())) &&
             isGslPointerType(Pointee);
    }
    if (!isa<ReturnEscapeFact>(&OEF) || !isPointerLikeType(Pointee))
      return false;
    const OriginManager &OM = FactMgr.getOriginMgr();
    QualType R = Fn->getReturnType();
    return OM.hasOrigins(R) && !(R->isPointerOrReferenceType() &&
                                 OM.hasOrigins(R->getPointeeType()));
  }

  SourceLocation escapeLoc(const OriginEscapesFact &OEF) const {
    if (const auto *FieldEsc = dyn_cast<FieldEscapeFact>(&OEF)) {
      if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD))
        for (const CXXCtorInitializer *I : Ctor->inits())
          if (I->getMember() == FieldEsc->getFieldDecl() && I->getInit())
            return I->getInit()->getExprLoc();
      return FieldEsc->getFieldDecl()->getLocation();
    }
    return GetFactLoc(&OEF);
  }

  /// An entity that a parameter is captured by.
  struct Capturer {
    /// The index that a [[clang::lifetime_capture_by]] attribute uses for it.
    int Index;
    /// The field, global or parameter, if known.
    const ValueDecl *CapturedBy;
  };

  /// Records \p PVD if it escapes through \p OEF into an entity that its
  /// written [[clang::lifetime_capture_by]] attributes do not name. Inferred
  /// attributes are not verified.
  void checkCaptureBy(const ParmVarDecl &PVD, const OriginEscapesFact &OEF) {
    std::optional<Capturer> C = getCapturer(OEF);
    // A parameter cannot name itself as its capturer.
    if (!C || C->CapturedBy == &PVD)
      return;
    // A lifetimebound constructor parameter is captured by the constructed
    // object.
    if (C->Index == LifetimeCaptureByAttr::This &&
        isa<CXXConstructorDecl>(FD) && PVD.hasAttr<LifetimeBoundAttr>())
      return;
    const LifetimeCaptureByAttr *FirstWritten = nullptr;
    for (const auto *A : PVD.specific_attrs<LifetimeCaptureByAttr>()) {
      if (A->isImplicit())
        continue;
      if (!FirstWritten)
        FirstWritten = A;
      // FIXME: The capturers of a lambda's parameters are never resolved, so
      // they stay invalid and are not verified.
      if (llvm::any_of(A->params(), [&](int Idx) {
            return Idx == C->Index || Idx == LifetimeCaptureByAttr::Unknown ||
                   Idx == LifetimeCaptureByAttr::Invalid;
          }))
        return;
    }
    if (FirstWritten)
      CaptureByViolations.try_emplace(
          {&PVD, C->Index}, CaptureByViolation{FirstWritten, C->CapturedBy});
  }

  /// Returns the entity that a parameter escaping through \p OEF is captured
  /// by, if a [[clang::lifetime_capture_by]] attribute can name it.
  std::optional<Capturer> getCapturer(const OriginEscapesFact &OEF) const {
    // Index 0 names `this` only with an implicit object parameter; otherwise
    // it names the first parameter.
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    bool HasThis = MD && MD->isImplicitObjectMemberFunction();
    if (isa<FieldEscapeFact, ThisEscapeFact>(OEF)) {
      if (!HasThis)
        return std::nullopt;
      const auto *FieldEsc = dyn_cast<FieldEscapeFact>(&OEF);
      return Capturer{LifetimeCaptureByAttr::This,
                      FieldEsc ? FieldEsc->getFieldDecl() : nullptr};
    }
    if (const auto *GlobalEsc = dyn_cast<GlobalEscapeFact>(&OEF))
      return Capturer{LifetimeCaptureByAttr::Global, GlobalEsc->getGlobal()};
    if (const auto *ParamEsc = dyn_cast<ParamEscapeFact>(&OEF)) {
      const ParmVarDecl *Param = ParamEsc->getParam();
      return Capturer{static_cast<int>(Param->getFunctionScopeIndex()) +
                          (HasThis ? 1 : 0),
                      Param};
    }
    return std::nullopt;
  }

  /// Checks for use-after-free & use-after-return errors when an access path
  /// expires (e.g., a variable goes out of scope).
  ///
  /// When a path expires, all loans prefixed by that path expire. For example,
  /// if `x` expires, loans to `x`, `x.field`, and `x.field.*` all expire.
  /// This method examines all live origins and reports warnings for loans they
  /// hold that are prefixed by the expired path.
  /// Safe C++ drop check: a local whose destructor may read what it borrows
  /// is destroyed after every local declared later, on any exit, an
  /// exception's included. Holding a borrow of one at any point is refused,
  /// as Rust's drop check refuses it.
  llvm::SmallPtrSet<const VarDecl *, 4> DropOrderReported;
  void checkDropOrder(const Fact *F) {
    const SourceManager &SM = AST.getSourceManager();
    for (auto [W, OID] : FactMgr.getDropCheckOrigins()) {
      if (DropOrderReported.contains(W))
        continue;
      for (LoanID LID : LoanPropagation.getLoans(OID, F)) {
        const AccessPath &P =
            FactMgr.getLoanMgr().getLoan(LID)->getAccessPath();
        const auto *S = dyn_cast_or_null<VarDecl>(P.getAsValueDecl());
        // A temporary lives as long as the reference that extends it (a
        // range-for's __range included); one not extended dies within its
        // statement, so before any earlier holder.
        if (const MaterializeTemporaryExpr *MTE =
                P.getAsMaterializeTemporaryExpr()) {
          S = dyn_cast_or_null<VarDecl>(MTE->getExtendingDecl());
          if (!S || (!S->hasGlobalStorage() && !isa<ParmVarDecl>(S) && S != W &&
                     !SM.isBeforeInTranslationUnit(S->getLocation(),
                                                   W->getLocation()))) {
            DropOrderReported.insert(W);
            if (SemaHelper)
              SemaHelper->reportSafeCXXAt(W->getLocation(), 9);
            break;
          }
          continue;
        }
        if (!S || S == W || isa<ParmVarDecl>(S) || S->hasGlobalStorage() ||
            S->getDeclContext() != W->getDeclContext() ||
            !SM.isBeforeInTranslationUnit(W->getLocation(), S->getLocation()))
          continue;
        DropOrderReported.insert(W);
        if (SemaHelper)
          SemaHelper->reportSafeCXXAt(W->getLocation(), 9);
        break;
      }
    }
  }

  /// Safe C++: whether \p L may have been taken inside \p Try's try block,
  /// so that a handler of \p Try must end it. This is decided by where the
  /// loan was issued, not by what it points to, and fails closed: a loan is
  /// kept only when proven to come from outside the try block, that is:
  ///  - it is a function-entry loan of what the caller owns (a parameter's
  ///    target, *this and its fields), which no unwind inside this function
  ///    can end; or
  ///  - its issuing expression is in the function body, or in a constructor's
  ///    member initializers when the body is not a function-try-block, and
  ///    the try block is not among its ancestors.
  /// Anything else, such as an expression the parent map does not reach, is
  /// taken inside.
  bool takenInsideTry(const Loan &L, const CXXTryStmt &Try) {
    const Expr *E = L.getIssueExpr();
    if (!E)
      return !L.getAccessPath().getAsPlaceholderBase();
    const ParentMap &PM = ADC.getParentMap();
    const Stmt *Block = Try.getTryBlock();
    const Stmt *S = E;
    for (const Stmt *P = PM.getParent(S); P; P = PM.getParent(S)) {
      if (S == Block)
        return true;
      S = P;
    }
    if (S == Block)
      return true;
    const Stmt *Body = ADC.getBody();
    if (S == Body)
      return false;
    if (const auto *Ctor = dyn_cast_or_null<CXXConstructorDecl>(FD);
        Ctor && Body != &Try)
      for (const CXXCtorInitializer *I : Ctor->inits())
        if (I->getInit() == S)
          return false;
    return true;
  }

  void checkExpiry(const ExpireFact *EF) {
    if (const CXXTryStmt *Try = EF->getHandledTry()) {
      checkHandlerEntry(EF, *Try);
      return;
    }
    const AccessPath &ExpiredPath = EF->getAccessPath();
    LiveOriginSet Origins = LiveOrigins.getLiveOriginsAt(EF);
    for (const LivenessMap &Live : {Origins.Persistent, Origins.BlockLocal})
      for (auto &[OID, LiveInfo] : Live) {
        LoanSet HeldLoans = LoanPropagation.getLoans(OID, EF);
        for (LoanID HeldLoanID : HeldLoans) {
          const Loan *HeldLoan = FactMgr.getLoanMgr().getLoan(HeldLoanID);
          if (!ExpiredPath.isPrefixOf(HeldLoan->getAccessPath()))
            continue;
          // HeldLoan is expired because its base or itself is expired.
          PendingWarning &CurWarning = FinalWarningsMap[HeldLoan->getID()];
          // Skip if we already have a dominating causing fact.
          if (CurWarning.CausingFactDominatesExpiry)
            continue;
          if (causingFactDominatesExpiry(LiveInfo.Kind))
            CurWarning.CausingFactDominatesExpiry = true;
          CurWarning.CausingFact = LiveInfo.CausingFact;
          CurWarning.ExpiryLoc = EF->getExpiryLoc();
          CurWarning.InvalidatedByExpr = nullptr;
          CurWarning.EndedByHandler = false;
        }
      }
  }

  /// Safe C++: the unwind into a handler may have destroyed anything a loan
  /// taken in the try block points to, so the handler ends all of them.
  void checkHandlerEntry(const ExpireFact *EF, const CXXTryStmt &Try) {
    LiveOriginSet Origins = LiveOrigins.getLiveOriginsAt(EF);
    for (const LivenessMap &Live : {Origins.Persistent, Origins.BlockLocal})
      for (auto &[OID, LiveInfo] : Live)
        for (LoanID HeldLoanID : LoanPropagation.getLoans(OID, EF)) {
          const Loan *HeldLoan = FactMgr.getLoanMgr().getLoan(HeldLoanID);
          if (!takenInsideTry(*HeldLoan, Try))
            continue;
          PendingWarning &CurWarning = FinalWarningsMap[HeldLoan->getID()];
          if (CurWarning.CausingFactDominatesExpiry)
            continue;
          if (causingFactDominatesExpiry(LiveInfo.Kind))
            CurWarning.CausingFactDominatesExpiry = true;
          CurWarning.CausingFact = LiveInfo.CausingFact;
          CurWarning.ExpiryLoc = EF->getExpiryLoc();
          CurWarning.InvalidatedByExpr = nullptr;
          CurWarning.EndedByHandler = true;
        }
  }

  /// Checks for use-after-invalidation errors when a container is modified.
  ///
  /// When a container is invalidated, loans pointing into its interior are
  /// invalidated. For example, if container `v` is invalidated, iterators with
  /// loans to `v.*` are invalidated. This method finds live origins holding
  /// such loans and reports warnings. A loan is invalidated if its path extends
  /// an invalidated container's path (e.g., `v.*` extends `v`).
  void checkSafeCXXCall(const SafeCXXCallFact *F) {
    if (!SemaHelper)
      return;
    if (F->isViewEntry()) {
      checkViewEntry(F);
      return;
    }
    using K = SafeCXXCallFact::ArgKind;
    llvm::ArrayRef<SafeCXXCallFact::Arg> Args = F->getArgs();
    const LoanManager &LM = FactMgr.getLoanMgr();
    auto Loans = [&](unsigned I) {
      return LoanPropagation.getLoans(Args[I].OID, F);
    };
    auto PathOf = [&](LoanID L) {
      return safeCXXPath(LM.getLoan(L)->getAccessPath());
    };
    auto Depth = [&](LoanID L) {
      return LoanManager::interiorDepth(LM.getLoan(L)->getAccessPath());
    };
    auto Partners = [&](unsigned I, unsigned J) {
      return (Args[I].K == K::RangeEnd && Args[I].Partner == (int)J) ||
             (Args[J].K == K::RangeEnd && Args[J].Partner == (int)I);
    };
    // Rust's rule for &mut: a mutable argument overlaps no other argument.
    for (unsigned I = 0; I < Args.size(); ++I)
      for (unsigned J = I + 1; J < Args.size(); ++J) {
        // An __unsafe class argument is listed twice (the object, what it
        // borrows): two views of one argument.
        if (Args[I].E == Args[J].E)
          continue;
        // A borrow inside another argument is compared only with what a
        // lambda changes through its captures.
        using LA = SafeCXXCallFact::LibraryAlias;
        if ((Args[I].Alias == LA::Inner && Args[J].Alias != LA::Capture) ||
            (Args[J].Alias == LA::Inner && Args[I].Alias != LA::Capture))
          continue;
        // Two iterators a view class constructor stores: its methods take
        // the fields to be apart, so they are compared as two spans are.
        bool Stored = Args[I].Stored && Args[J].Stored;
        if ((Partners(I, J) && !Stored) || Args[I].K == K::Position ||
            Args[J].K == K::Position || (Args[I].InPlace && Args[J].InPlace))
          continue;
        // Positions into one range given together (first, middle, last) are
        // the normal form; only an output iterator must not overlap them.
        auto IsIter = [&](unsigned X) {
          return Args[X].K == K::Other || Args[X].K == K::RangeEnd;
        };
        // A user function's iterators of different ranges are assumed apart
        // in its body, so they are compared like any other arguments.
        bool OtherRange = Args[I].Range >= 0 && Args[J].Range >= 0 &&
                          Args[I].Range != Args[J].Range;
        if (IsIter(I) && IsIter(J) && Args[I].Output == Args[J].Output &&
            !OtherRange && !Stored)
          continue;
        if (!aliasAllowed(F, Args[I], Args[J]) &&
            borrowsConflict(F, Args[I], Args[J])) {
          SemaHelper->reportSafeCXXOverlap(Args[J].E, Args[I].E, F->getCall());
          return;
        }
      }
    // A position must point into the call's object. Below an element of
    // another container (depth > 0) loans cannot tell the elements apart, so
    // only X.method(X.begin()) on one variable X is accepted there.
    int Obj = F->getObject();
    for (unsigned I = 0; I < Args.size(); ++I) {
      if (Args[I].K != K::Position)
        continue;
      LoanSet Held = Loans(I);
      bool OK = Obj >= 0 && !Held.isEmpty();
      for (LoanID L : Held) {
        bool Inside = false;
        if (Obj >= 0)
          for (LoanID O : Loans(Obj))
            if (safeCXXIsPrefix(PathOf(O), PathOf(L), /*Strict=*/true) &&
                (Depth(O) == 0 || Args[I].SameVar))
              Inside = true;
        OK &= Inside;
      }
      if (!OK)
        SemaHelper->reportSafeCXXCall(Args[I].E, 1);
    }
    for (unsigned I = 0; I < Args.size(); ++I) {
      if (Args[I].K != K::RangeEnd || Args[I].Partner < 0)
        continue;
      LoanSet Held = Loans(I), First = Loans(Args[I].Partner);
      bool OK = !Held.isEmpty() && !First.isEmpty();
      for (LoanID L : Held) {
        bool Same = false;
        for (LoanID P : First)
          if (safeCXXIsPrefix(PathOf(P), PathOf(L), /*Strict=*/false) &&
              safeCXXIsPrefix(PathOf(L), PathOf(P), /*Strict=*/false) &&
              (Depth(L) <= 1 || Args[I].SameVar))
            Same = true;
        OK &= Same;
      }
      if (!OK)
        SemaHelper->reportSafeCXXCall(Args[I].E, 2);
    }
  }

  // The one way a library call may get two overlapping arguments
  // (FactsGenerator's markLibraryAliases). CopiedValue: below. Exchange: every overlapping pair
  // of loans names one place at one depth (equal paths, no '**', not
  // saturated), never one place inside the other.
  bool aliasAllowed(const Fact *F, const SafeCXXCallFact::Arg &X,
                    const SafeCXXCallFact::Arg &Y) {
    using LA = SafeCXXCallFact::LibraryAlias;
    const LoanManager &LM = FactMgr.getLoanMgr();
    const SafeCXXCallFact *CF = cast<SafeCXXCallFact>(F);
    int Obj = CF->getObject();
    const SafeCXXCallFact::Arg *ObjArg =
        Obj >= 0 ? &CF->getArgs()[Obj] : nullptr;
    // CopiedValue: each loan of the value that overlaps the container is an
    // element of it: the container's path and one element step.
    if ((&X == ObjArg && Y.Alias == LA::CopiedValue) ||
        (&Y == ObjArg && X.Alias == LA::CopiedValue)) {
      const SafeCXXCallFact::Arg &V = &X == ObjArg ? Y : X;
      for (LoanID A : LoanPropagation.getLoans(ObjArg->OID, F))
        for (LoanID B : LoanPropagation.getLoans(V.OID, F)) {
          const AccessPath &PA = LM.getLoan(A)->getAccessPath();
          const AccessPath &PB = LM.getLoan(B)->getAccessPath();
          SafeCXXPath SA = safeCXXPath(PA), SB = safeCXXPath(PB);
          if (!safeCXXMayOverlap(SA, SB))
            continue;
          if (LoanManager::isSaturated(PB) ||
              SB.Elems.size() != SA.Elems.size() + 1 ||
              !safeCXXIsPrefix(SA, SB, /*Strict=*/true) ||
              !SB.Elems.back().isInterior() || SB.Elems.back().isAnyDepth())
            return false;
        }
      return true;
    }
    if (X.Alias != LA::Exchange || Y.Alias != LA::Exchange)
      return false;
    for (LoanID A : LoanPropagation.getLoans(X.OID, F))
      for (LoanID B : LoanPropagation.getLoans(Y.OID, F)) {
        const AccessPath &PA = LM.getLoan(A)->getAccessPath();
        const AccessPath &PB = LM.getLoan(B)->getAccessPath();
        SafeCXXPath SA = safeCXXPath(PA), SB = safeCXXPath(PB);
        if (!safeCXXMayOverlap(SA, SB))
          continue;
        if (LoanManager::isSaturated(PA) || LoanManager::isSaturated(PB) ||
            SA.Elems.size() != SB.Elems.size())
          return false;
        for (unsigned K = 0; K < SA.Elems.size(); ++K)
          if (SA.Elems[K].isAnyDepth() || SB.Elems[K].isAnyDepth() ||
              SA.Elems[K].isField() != SB.Elems[K].isField())
            return false;
      }
    return true;
  }

  // Call-site rule 5 (Rust's rule for &mut) on two borrows: they conflict if
  // either can write (a mutable argument, an iterator an algorithm writes
  // through, an element of a value whose elements can move memory) and
  // their loans may overlap. The mutable-argument rule and the multi-borrow
  // entry check both use it, so they are the same rule.
  bool borrowsConflict(const Fact *F, const SafeCXXCallFact::Arg &X,
                       const SafeCXXCallFact::Arg &Y) {
    auto Writes = [](const SafeCXXCallFact::Arg &A) {
      return A.K == SafeCXXCallFact::ArgKind::Mutable || A.Writes;
    };
    if (!Writes(X) && !Writes(Y))
      return false;
    const LoanManager &LM = FactMgr.getLoanMgr();
    for (LoanID A : LoanPropagation.getLoans(X.OID, F))
      for (LoanID B : LoanPropagation.getLoans(Y.OID, F))
        if (safeCXXMayOverlap(safeCXXPath(LM.getLoan(A)->getAccessPath()),
                              safeCXXPath(LM.getLoan(B)->getAccessPath())))
          return true;
    return false;
  }

  // Borrows entering a multi-borrow value (FactsGenerator's
  // checkMultiBorrowEntry). Its origin holds every element's loans, so a new
  // borrow that conflicts with none of them conflicts with no element, in
  // either direction: a const view entering is compared with elements that
  // can write, as a writable one is with every element.
  void checkViewEntry(const SafeCXXCallFact *F) {
    using E = SafeCXXCallFact::ViewEntry;
    llvm::ArrayRef<SafeCXXCallFact::Arg> Args = F->getArgs();
    for (const SafeCXXCallFact::Arg &A : Args)
      if (A.Entry == E::Fill) {
        SemaHelper->reportSafeCXXCall(A.E, 11);
        return;
      }
    for (unsigned I = 0; I < Args.size(); ++I) {
      if (Args[I].Entry != E::Compare && Args[I].Entry != E::Pairwise)
        continue;
      for (unsigned J = 0; J < Args.size(); ++J) {
        bool Against = Args[J].Entry == E::Target ||
                       (J < I && Args[I].Entry == E::Pairwise &&
                        Args[J].Entry == E::Pairwise);
        if (Against && borrowsConflict(F, Args[I], Args[J])) {
          SemaHelper->reportSafeCXXCall(Args[I].E, 10);
          return;
        }
      }
    }
  }

  // Element by element, not mayMatch: a loan's own path against the P.**
  // path of a parameter's targets.
  static bool exactPrefix(const AccessPath &A, const AccessPath &B) {
    if (!A.isPrefixOf(B))
      return false;
    return std::equal(A.getElements().begin(), A.getElements().end(),
                      B.getElements().begin());
  }

  /// Safe C++: whether Q lies in what a parameter borrows (a P.** region)
  /// that is not inside P: a change to P's object cannot end it.
  bool crossesParamTargets(const AccessPath &P, const AccessPath &Q) const {
    const LoanManager &LM = FactMgr.getLoanMgr();
    for (unsigned ID : LM.getParamTargetsLoans()) {
      LoanID TID;
      TID.Value = ID;
      const AccessPath &T = LM.getLoan(TID)->getAccessPath();
      if (exactPrefix(T, Q) && exactPrefix(P, T) &&
          P.getElements().size() < T.getElements().size())
        return true;
    }
    return false;
  }

  /// Safe C++: whether origin \p OID is a [[clang::lifetime_capture_by]]
  /// target parameter's own, holding \p L, the loan of the object it names.
  /// The parameter names the caller's container for the whole body (as a
  /// variable does), so growing that container does not end it. A local
  /// reference bound to it holds the same loan in its own origin and still
  /// ends.
  bool isCaptureTargetName(OriginID OID, const Loan *L) const {
    const auto *Fn = dyn_cast<FunctionDecl>(FD);
    const PlaceholderBase *PB = L->getAccessPath().getAsPlaceholderBase();
    const ParmVarDecl *P = PB ? PB->getParmVarDecl() : nullptr;
    if (!Fn || !P || !AST.getLangOpts().SafeCXX ||
        !L->getAccessPath().getElements().empty() ||
        !P->getType()->isReferenceType() || !isCaptureByTarget(Fn, P))
      return false;
    OriginList *Own = FactMgr.getOriginMgr().getOrCreateList(P);
    return Own && Own->getOuterOriginID() == OID;
  }

  void checkInvalidation(const InvalidateOriginFact *IOF) {
    OriginID InvalidatedOrigin = IOF->getInvalidatedOrigin();
    /// Get loans directly pointing to the invalidated container
    LoanSet DirectlyInvalidatedLoans =
        LoanPropagation.getLoans(InvalidatedOrigin, IOF);
    std::optional<LoanSet> ObjectTargetLoans;
    if (std::optional<OriginID> T = IOF->getObjectTargets())
      ObjectTargetLoans = LoanPropagation.getLoans(*T, IOF);
    auto IsInvalidated = [&](const Loan *L) {
      // A view class object changed by a non-const call keeps borrowing
      // objects outside it; a write through them is a fact of its own.
      if (ObjectTargetLoans && ObjectTargetLoans->contains(L->getID()))
        return false;
      // $this.** in a view class's method stands for what the view refers
      // to, which outlives the call; it invalidates borrows into those
      // targets but is not itself a borrow that can dangle.
      if (FactMgr.getLoanMgr().isThisTargetsLoan(L->getID()))
        return false;
      // Safe C++: the call goes through these very borrows, which stay valid
      // (writing through a borrow invalidates the others, as in Rust). A
      // different borrow, even at an equal path, is still judged below.
      if (IOF->isInteriorOnly() &&
          DirectlyInvalidatedLoans.contains(L->getID()))
        return false;
      // Safe C++: what a parameter borrows (P.**, P.**.**) is written as a
      // path under P but lies outside the object: the caller owns it, and
      // the caller's own check refused handing over a writable object that
      // borrows its own inside (f(p) with p.second viewing p.first). So a
      // change to the object, or to what it borrows, cannot end these
      // loans. A change that can (a write through a view the parameter
      // holds) ends the borrows taken from them, which are not P.** loans.
      // What the callee stores into the object instead is followed by the
      // caller (handleSafeCXXOutParamFlow).
      if (IOF->isInteriorOnly() &&
          FactMgr.getLoanMgr().isParamTargetsLoan(L->getID()))
        return false;
      for (LoanID InvalidID : DirectlyInvalidatedLoans) {
        const Loan *InvalidL = FactMgr.getLoanMgr().getLoan(InvalidID);
        const AccessPath &P = InvalidL->getAccessPath();
        const AccessPath &Q = L->getAccessPath();
        // Safe C++: a borrow in what a parameter borrows, past P (P.** for a
        // view parameter, in.substr(1) taken from it), lies outside the
        // object: neither a change to it nor its end (in = t) reaches there.
        if (crossesParamTargets(P, Q))
          continue;
        if (!IOF->isInteriorOnly()) {
          if (P.isPrefixOf(Q))
            return true;
          continue;
        }
        // Safe C++: only a borrow of something inside the object can dangle.
        // A borrow at the length cap may stand for a deeper one.
        if (safeCXXInvalidates(safeCXXPath(P), safeCXXPath(Q),
                               LoanManager::isSaturated(Q)))
          return true;
      }
      return false;
    };
    // For each live origin, check if it holds an invalidated loan and report.
    LiveOriginSet Origins = LiveOrigins.getLiveOriginsAt(IOF);
    for (const LivenessMap &Live : {Origins.Persistent, Origins.BlockLocal})
      for (auto &[OID, LiveInfo] : Live) {
        // The borrow is judged by what holds it, not by the loan: one loan
        // into a deque is both the iterator it came from and the reference
        // *it gave, and only the iterator dies at push_back.
        if (IOF->keepsElementReferences() &&
            isSafeCXXElementAddressType(
                FactMgr.getOriginMgr().getOrigin(OID).Ty))
          continue;
        LoanSet HeldLoans = LoanPropagation.getLoans(OID, IOF);
        for (LoanID LiveLoanID : HeldLoans)
          if (const Loan *L = FactMgr.getLoanMgr().getLoan(LiveLoanID);
              !isCaptureTargetName(OID, L) && IsInvalidated(L)) {
            bool CurDomination = causingFactDominatesExpiry(LiveInfo.Kind);
            bool LastDomination =
                FinalWarningsMap.lookup(LiveLoanID).CausingFactDominatesExpiry;
            if (!LastDomination) {
              FinalWarningsMap[LiveLoanID] = {
                  /*ExpiryLoc=*/{},
                  /*CausingFact=*/LiveInfo.CausingFact,
                  /*InvalidatedByExpr=*/IOF->getInvalidationExpr(),
                  /*CausingFactDominatesExpiry=*/CurDomination};
            }
          }
      }
  }

  void issuePendingWarnings() {
    llvm::TimeTraceScope TimeTrace("IssuePendingWarnings");
    if (!SemaHelper)
      return;
    std::set<std::tuple<const void *, void *, const Expr *, unsigned>>
        Reported;
    // Query MovedLoans at the causing fact rather than at an individual
    // ExpireFact, so converging paths (e.g. separate returns) automatically
    // reuse MovedLoansAnalysis's may-move join.
    auto GetMovedExpr = [this](ProgramPoint P, LoanID LID) -> const Expr * {
      if (auto *ME = MovedLoans.getMovedLoans(P).lookup(LID))
        return *ME;
      return nullptr;
    };
    for (const auto &[LID, Warning] : FinalWarningsMap) {
      const Loan *L = FactMgr.getLoanMgr().getLoan(LID);
      const Expr *IssueExpr = L->getIssueExpr();
      const ParmVarDecl *InvalidatedPVD = nullptr;
      if (const PlaceholderBase *PB = L->getAccessPath().getAsPlaceholderBase())
        InvalidatedPVD = PB->getParmVarDecl();

      llvm::PointerUnion<const UseFact *, const OriginEscapesFact *>
          CausingFact = Warning.CausingFact;
      SourceLocation ExpiryLoc = Warning.ExpiryLoc;
      // A loan a handler ended is reported the same way however it is used
      // afterwards (read, returned, stored), at the handler.
      if (Warning.EndedByHandler && !Warning.InvalidatedByExpr && IssueExpr) {
        if (!Reported
                 .insert({IssueExpr, CausingFact.getOpaqueValue(), nullptr,
                          ExpiryLoc.getRawEncoding()})
                 .second)
          continue;
        const auto *UF = dyn_cast<const UseFact *>(CausingFact);
        const Fact *Causing =
            UF ? static_cast<const Fact *>(UF)
               : cast<const OriginEscapesFact *>(CausingFact);
        llvm::SmallVector<const Expr *> ExprChain = getExprChain(
            LoanPropagation.buildOriginFlowChain(Causing, LID, Cfg));
        SemaHelper->reportUseAfterScope(
            IssueExpr,
            UF ? UF->getUseSite() : UseSite::at(GetFactLoc(CausingFact)),
            /*MovedExpr=*/nullptr, ExpiryLoc, ExprChain,
            /*EndedByHandler=*/true);
        continue;
      }
      // Loans taken at one expression at several depths (a.* and a.*.**,
      // as a flow into an argument at any depth makes) would each report
      // the same error.
      if (const void *Of = IssueExpr ? static_cast<const void *>(IssueExpr)
                                     : InvalidatedPVD;
          Of && !Reported
                      .insert({Of, CausingFact.getOpaqueValue(),
                               Warning.InvalidatedByExpr,
                               ExpiryLoc.getRawEncoding()})
                      .second)
        continue;

      if (const auto *UF = dyn_cast<const UseFact *>(CausingFact)) {
        llvm::SmallVector<const Expr *> ExprChain =
            getExprChain(LoanPropagation.buildOriginFlowChain(UF, LID, Cfg));
        const UseSite &Use = UF->getUseSite();
        if (Warning.InvalidatedByExpr) {
          if (IssueExpr)
            // Use-after-invalidation of an object on stack.
            SemaHelper->reportUseAfterInvalidation(
                IssueExpr, Use, Warning.InvalidatedByExpr, ExprChain);
          else if (InvalidatedPVD)
            // Use-after-invalidation of a parameter.
            SemaHelper->reportUseAfterInvalidation(
                InvalidatedPVD, Use, Warning.InvalidatedByExpr, ExprChain);
          else
            // Safe C++: a borrow of this object or one of its fields, which
            // has neither an expression nor a parameter to name.
            SemaHelper->reportSafeCXXCall(Warning.InvalidatedByExpr, 3);

        } else
          // Scope-based expiry (use-after-scope).
          SemaHelper->reportUseAfterScope(IssueExpr, Use, GetMovedExpr(UF, LID),
                                          ExpiryLoc, ExprChain);

      } else if (const auto *OEF =
                     dyn_cast<const OriginEscapesFact *>(CausingFact)) {
        llvm::SmallVector<const Expr *> ExprChain =
            getExprChain(LoanPropagation.buildOriginFlowChain(OEF, LID, Cfg));
        const Expr *MovedExpr =
            Warning.InvalidatedByExpr ? nullptr : GetMovedExpr(OEF, LID);
        if (Warning.InvalidatedByExpr) {
          if (const auto *FieldEscape = dyn_cast<FieldEscapeFact>(OEF)) {
            // Invalidated object escapes to a field.
            if (IssueExpr)
              // Invalidated object on stack escapes to a field.
              SemaHelper->reportInvalidatedField(
                  IssueExpr, FieldEscape->getFieldDecl(),
                  Warning.InvalidatedByExpr, ExprChain);
            else if (InvalidatedPVD)
              // Invalidated parameter escapes to a field.
              SemaHelper->reportInvalidatedField(
                  InvalidatedPVD, FieldEscape->getFieldDecl(),
                  Warning.InvalidatedByExpr, ExprChain);
          } else if (const auto *GlobalEscape =
                         dyn_cast<GlobalEscapeFact>(OEF)) {
            // Invalidated object escapes to global or static storage.
            if (IssueExpr)
              // Invalidated object on stack escapes to global or static
              // storage.
              SemaHelper->reportInvalidatedGlobal(
                  IssueExpr, GlobalEscape->getGlobal(),
                  Warning.InvalidatedByExpr, ExprChain);
            else if (InvalidatedPVD)
              // Invalidated parameter escapes to global or static storage.
              SemaHelper->reportInvalidatedGlobal(
                  InvalidatedPVD, GlobalEscape->getGlobal(),
                  Warning.InvalidatedByExpr, ExprChain);
          } else if (isa<ReturnEscapeFact, ThisEscapeFact, ParamEscapeFact>(
                         OEF)) {
            // An invalidated loan is returned, or is still held by the object
            // (or an __unsafe class object taken by reference) at the exit.
            const auto *RetEscape = dyn_cast<ReturnEscapeFact>(OEF);
            UseSite Use = RetEscape
                              ? UseSite::fromExpr(*RetEscape->getReturnExpr())
                          : isa<ThisEscapeFact>(OEF)
                              ? UseSite::at(cast<ThisEscapeFact>(OEF)->getLoc())
                              : UseSite::at(FD->getEndLoc());
            if (IssueExpr)
              SemaHelper->reportUseAfterInvalidation(
                  IssueExpr, Use, Warning.InvalidatedByExpr, ExprChain);
            else if (InvalidatedPVD)
              SemaHelper->reportUseAfterInvalidation(
                  InvalidatedPVD, Use, Warning.InvalidatedByExpr, ExprChain);
          } else
            llvm_unreachable("Unhandled OriginEscapesFact type");
        } else if (const auto *RetEscape = dyn_cast<ReturnEscapeFact>(OEF)) {
          // Return stack address.
          SemaHelper->reportUseAfterReturn(
              IssueExpr, RetEscape->getReturnExpr(), MovedExpr, ExprChain);
        } else if (const auto *FieldEscape = dyn_cast<FieldEscapeFact>(OEF)) {
          // Dangling field.
          bool IsCapturedByLambda =
              FactMgr.isFieldCapturedByLambda(FieldEscape->getFieldDecl());
          SemaHelper->reportDanglingField(
              IssueExpr, FieldEscape->getFieldDecl(), MovedExpr,
              IsCapturedByLambda, ExpiryLoc, ExprChain);
        } else if (const auto *GlobalEscape = dyn_cast<GlobalEscapeFact>(OEF)) {
          // Global escape.
          bool IsMain = false;
          if (const auto *Func = dyn_cast_if_present<FunctionDecl>(FD))
            IsMain = Func->isMain();
          SemaHelper->reportDanglingGlobal(IssueExpr, GlobalEscape->getGlobal(),
                                           MovedExpr, ExpiryLoc, ExprChain,
                                           IsMain);
        } else if (isa<ParamEscapeFact>(OEF))
          // Safe C++: a borrow still held at the exit by an __unsafe class
          // object the caller passed by reference.
          SemaHelper->reportUseAfterScope(
              IssueExpr, UseSite::at(FD->getEndLoc()), MovedExpr, ExpiryLoc,
              getExprChain(
                  LoanPropagation.buildOriginFlowChain(OEF, LID, Cfg)));
        else if (const auto *ThisEscape = dyn_cast<ThisEscapeFact>(OEF))
          // A borrow is still held by the object (e.g. captured via
          // lifetime_capture_by_this) when the captured local goes out of
          // scope; reuse the use-after-scope diagnostic at the capturing
          // method.
          SemaHelper->reportUseAfterScope(
              IssueExpr, UseSite::at(ThisEscape->getLoc()), MovedExpr,
              ExpiryLoc,
              getExprChain(
                  LoanPropagation.buildOriginFlowChain(OEF, LID, Cfg)));
        else
          llvm_unreachable("Unhandled OriginEscapesFact type");
      } else
        llvm_unreachable("Unhandled CausingFact type");
    }
  }

  // Returns declarations that should be annotated with lifetime attributes
  // in order to annotate FDef: the canonical declaration and the earliest
  // redeclarations in each other file. This defines the placement policy for
  // lifetime annotations. Each target is paired with its corresponding warning
  // scope.
  llvm::SmallVector<std::pair<const FunctionDecl *, WarningScope>, 2>
  getTargetDeclsForAttr(const FunctionDecl *FDef) {
    if (!FDef)
      return {};

    assert(FDef->isThisDeclarationADefinition() &&
           "Expected FunctionDecl to be a definition");

    const auto &SM = FDef->getASTContext().getSourceManager();

    auto GetFile = [&SM](const FunctionDecl *FD) {
      return SM.getFileID(SM.getExpansionLoc(FD->getLocation()));
    };

    const FileID DefFile = GetFile(FDef);
    const FunctionDecl *CanonicalDecl = FDef->getCanonicalDecl();
    llvm::SmallVector<std::pair<const FunctionDecl *, WarningScope>, 2> Targets{
        {CanonicalDecl, GetFile(CanonicalDecl) == DefFile
                            ? WarningScope::IntraTU
                            : WarningScope::CrossTU}};

    // Find the earliest redeclaration in each file other than the definition
    // file.
    auto AddCrossTUDecl = [&](const FunctionDecl *FD) {
      FileID File = GetFile(FD);
      if (File == DefFile)
        return;
      for (auto [SeenFD, _] : Targets)
        if (GetFile(SeenFD) == File)
          return;
      Targets.push_back({FD, WarningScope::CrossTU});
    };

    // We iterate in reverse order (from most recent to oldest) to find
    // the first declaration in each file.

    // Store in temporary variable to manually extend lifetime
    auto redecls = llvm::to_vector(FDef->redecls());

    for (const FunctionDecl *Redecl : llvm::reverse(redecls))
      AddCrossTUDecl(Redecl);

    return Targets;
  }

  void suggestWithScopeForParmVar(const ParmVarDecl *PVD,
                                  EscapingTarget EscapeTarget) {
    if (llvm::isa<const VarDecl *>(EscapeTarget))
      return;
    // Safe C++: callers take an __unsafe class member's result to borrow
    // every argument already, so the annotation would change nothing.
    if (getSafeCXXTrustedClassOf(cast<FunctionDecl>(FD)))
      return;

    for (auto [Decl, Scope] : getTargetDeclsForAttr(cast<FunctionDecl>(FD))) {
      const auto *ParmToAnnotate =
          Decl->getParamDecl(PVD->getFunctionScopeIndex());
      SemaHelper->suggestLifetimeboundToParmVar(Scope, ParmToAnnotate,
                                                EscapeTarget);
    }
  }

  void suggestWithScopeForImplicitThis(const CXXMethodDecl *MD,
                                       const Expr *EscapeExpr) {
    for (auto [Decl, Scope] : getTargetDeclsForAttr(MD)) {
      SemaHelper->suggestLifetimeboundToImplicitThis(
          Scope, cast<CXXMethodDecl>(Decl), EscapeExpr);
    }
  }

  // Safe C++: a function whose result borrows by the fixed elision rule gets
  // the contract its body actually has, so callers stop assuming sources it
  // never returns from (f(map, key) returning map[key] borrows map, not key).
  // Narrowing the elided set is always sound: other files, and callers checked
  // before this body, assume the wider set. A source outside the elided set is
  // sound only when every caller sees the inferred contract: the function is
  // internal, first declared at its definition (so no caller came earlier),
  // not recursive, and not a template instantiation.
  void inferSafeCXXReturnContract() {
    const auto *Fn = dyn_cast_or_null<FunctionDecl>(FD);
    if (!AST.getLangOpts().SafeCXX || !Fn || ReturnedParams.empty())
      return;
    if (const auto *MD = dyn_cast<CXXMethodDecl>(Fn); MD && !MD->isStatic())
      return;
    if (!safeCXXElidedLifetimeBound(Fn) || isSafeCXXUnsafeDecl(Fn))
      return;
    bool Narrowing = llvm::all_of(ReturnedParams, [](const ParmVarDecl *P) {
      return paramIsLifetimeBound(*P);
    });
    if (!Narrowing &&
        (Fn->isExternallyVisible() || Fn->getPreviousDecl() ||
         Fn->isReferenced() || Fn->isTemplateInstantiation() ||
         Fn->getTemplatedKind() != FunctionDecl::TK_NonTemplate))
      return;
    const FunctionDecl *Target = getDeclWithMergedLifetimeBoundAttrs(Fn);
    for (const ParmVarDecl *P : ReturnedParams) {
      auto *TP = const_cast<ParmVarDecl *>(
          Target->getParamDecl(P->getFunctionScopeIndex()));
      if (!TP->hasAttr<LifetimeBoundAttr>()) {
        TP->addAttr(LifetimeBoundAttr::CreateImplicit(AST, P->getLocation()));
        if (SemaHelper)
          SemaHelper->noteSafeCXXInferredLifetimeBound(TP);
      }
      AnnotationWarningsMap.erase(P);
    }
  }

  void suggestAnnotations() {
    if (!SemaHelper)
      return;
    if (!LSOpts.SuggestAnnotations)
      return;
    llvm::TimeTraceScope TimeTrace("SuggestAnnotations");
    for (auto [Target, EscapeTarget] : AnnotationWarningsMap) {
      if (const auto *PVD = dyn_cast<const ParmVarDecl *>(Target))
        suggestWithScopeForParmVar(PVD, EscapeTarget);
      else if (const auto *MD = dyn_cast<const CXXMethodDecl *>(Target)) {
        if (const auto *EscapeExpr = dyn_cast<const Expr *>(EscapeTarget))
          suggestWithScopeForImplicitThis(MD, EscapeExpr);
        else
          llvm_unreachable("Implicit this can only escape via Expr (return)");
      }
    }
  }

  void reportFieldOriginEscapes() {
    if (!SemaHelper)
      return;
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (!MD)
      return;
    llvm::TimeTraceScope TimeTrace("ReportFieldOriginEscapes");
    for (auto [Field, EscapeExpr] : FieldOriginEscapesMap)
      SemaHelper->reportFieldOriginEscape(MD, Field, EscapeExpr);
  }

  void reportNoescapeViolations() {
    llvm::TimeTraceScope TimeTrace("ReportNoescapeViolations");
    for (auto [PVD, EscapeTarget] : NoescapeWarningsMap) {
      if (const auto *E = dyn_cast<const Expr *>(EscapeTarget))
        SemaHelper->reportNoescapeViolation(PVD, E);
      else if (const auto *FD = dyn_cast<const FieldDecl *>(EscapeTarget))
        SemaHelper->reportNoescapeViolation(PVD, FD);
      else if (const auto *G = dyn_cast<const VarDecl *>(EscapeTarget))
        SemaHelper->reportNoescapeViolation(PVD, G);
      else if (const auto *MD = dyn_cast<const CXXMethodDecl *>(EscapeTarget))
        SemaHelper->reportNoescapeViolation(PVD, MD);
      else
        llvm_unreachable("Unhandled EscapingTarget type");
    }
  }

  void reportCaptureByViolations() {
    if (!SemaHelper)
      return;
    for (const auto &[Key, Violation] : CaptureByViolations)
      SemaHelper->reportCaptureByViolation(Key.first, Violation.Attr,
                                           Key.second, Violation.CapturedBy);
  }

  void reportLifetimeboundViolations() {
    llvm::TimeTraceScope TimeTrace("ReportLifetimeboundViolations");
    if (!isa<FunctionDecl>(FD))
      return;
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && getImplicitObjectParamLifetimeBoundAttr(MD) &&
        !VerifiedLiftimeboundEscapes.contains(MD))
      SemaHelper->reportLifetimeboundViolation(MD);
    for (const ParmVarDecl *PVD : cast<FunctionDecl>(FD)->parameters()) {
      if (!PVD->hasAttr<LifetimeBoundAttr>())
        continue;
      bool isImplicit = PVD->getAttr<LifetimeBoundAttr>()->isImplicit();
      bool Escapes = VerifiedLiftimeboundEscapes.contains(PVD);
      assert((!isImplicit || Escapes || isInStlNamespace(FD)) &&
             "Implicit lifetimebound parameters "
             "should escape through return");
      if (!isImplicit && !Escapes)
        SemaHelper->reportLifetimeboundViolation(PVD);
    }
  }

  // Reports lifetimebound attributes that are placed on a function definition
  // but not on the corresponding declaration.
  void reportMisplacedLifetimebound() {
    llvm::TimeTraceScope TimeTrace("ReportMisplacedLifetimebound");
    const FunctionDecl *FDef = dyn_cast<FunctionDecl>(FD);
    if (!FDef)
      return;

    auto TargetDecls = getTargetDeclsForAttr(FDef);
    // Check if implicit 'this' has lifetimebound on definition but not on
    // declaration.
    if (const auto *MDef = dyn_cast<CXXMethodDecl>(FDef);
        MDef && getDirectImplicitObjectLifetimeBoundAttr(MDef))
      for (auto [Decl, Scope] : TargetDecls) {
        const auto *MDecl = cast<CXXMethodDecl>(Decl);
        if (!getDirectImplicitObjectLifetimeBoundAttr(MDecl))
          SemaHelper->reportMisplacedLifetimebound(Scope, MDef, MDecl);
      }

    // Check each parameter for explicit lifetimebound on definition but not on
    // declaration.
    for (const auto *PDef : FDef->parameters()) {
      const auto *Attr = PDef->getAttr<LifetimeBoundAttr>();
      if (!Attr || Attr->isImplicit())
        continue;
      for (auto [Decl, Scope] : TargetDecls) {
        const auto *PDecl = Decl->getParamDecl(PDef->getFunctionScopeIndex());
        if (!PDecl->hasAttr<LifetimeBoundAttr>())
          SemaHelper->reportMisplacedLifetimebound(Scope, PDef, PDecl);
      }
    }
  }

  void reportInapplicableLifetimebound() {
    llvm::TimeTraceScope TimeTrace("ReportInapplicableLifetimebound");
    const auto *FDef = dyn_cast<FunctionDecl>(FD);
    if (!FDef)
      return;

    // If analyzed function is a template definition or an implicit
    // instantiation, skip.
    if (FDef->getTemplatedKind() == FunctionDecl::TK_FunctionTemplate ||
        FDef->getTemplateSpecializationKind() == TSK_ImplicitInstantiation)
      return;

    for (const auto &PVD : FDef->parameters())
      if (PVD->hasAttr<LifetimeBoundAttr>() &&
          !FactMgr.getOriginMgr().hasOrigins(PVD->getType(),
                                             /*IntrinsicOnly=*/true))
        SemaHelper->reportInapplicableLifetimebound(PVD);
  }

  void inferAnnotations() {
    for (auto [Target, EscapeTarget] : AnnotationWarningsMap) {
      if (const auto *MD = dyn_cast<const CXXMethodDecl *>(Target)) {
        if (!implicitObjectParamIsLifetimeBound(MD))
          SemaHelper->addLifetimeBoundToImplicitThis(cast<CXXMethodDecl>(MD));
      } else if (const auto *PVD = dyn_cast<const ParmVarDecl *>(Target)) {
        const auto *FD = dyn_cast<FunctionDecl>(PVD->getDeclContext());
        if (!FD)
          continue;
        // Propagates inferred attributes via the most recent declaration to
        // ensure visibility for callers in post-order analysis.
        FD = getDeclWithMergedLifetimeBoundAttrs(FD);
        ParmVarDecl *InferredPVD = const_cast<ParmVarDecl *>(
            FD->getParamDecl(PVD->getFunctionScopeIndex()));
        if (!InferredPVD->hasAttr<LifetimeBoundAttr>())
          InferredPVD->addAttr(
              LifetimeBoundAttr::CreateImplicit(AST, PVD->getLocation()));
      }
    }
  }

  /// Extract expressions from the origin flow chain for diagnostic purposes.
  ///
  /// Given a chain of origins that shows how a loan propagates, this function
  /// extracts the corresponding expressions for each origin. Origins that refer
  /// to declarations (rather than expressions) are skipped.
  llvm::SmallVector<const Expr *>
  getExprChain(llvm::ArrayRef<OriginID> OriginFlowChain) {
    llvm::SmallVector<const Expr *> rs;
    for (const OriginID CurrOID : OriginFlowChain)
      if (const Expr *CurrExpr =
              FactMgr.getOriginMgr().getOrigin(CurrOID).getExpr())
        rs.push_back(CurrExpr);
    return rs;
  }
};
} // namespace

void runLifetimeChecker(const LoanPropagationAnalysis &LP,
                        const MovedLoansAnalysis &MovedLoans,
                        const LiveOriginsAnalysis &LO, FactManager &FactMgr,
                        AnalysisDeclContext &ADC,
                        LifetimeSafetySemaHelper *SemaHelper,
                        const LifetimeSafetyOpts &LSOpts) {
  llvm::TimeTraceScope TimeProfile("LifetimeChecker");
  LifetimeChecker Checker(LP, MovedLoans, LO, FactMgr, ADC, SemaHelper, LSOpts);
}

} // namespace clang::lifetimes::internal
