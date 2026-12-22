//===--- SemaLifetimeSafety.h - Sema support for lifetime safety =---------==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines the Sema-specific implementation for lifetime safety
//  analysis. It provides diagnostic reporting and helper functions that bridge
//  the lifetime safety analysis framework with Sema's diagnostic engine.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_SEMA_SEMALIFETIMESAFETY_H
#define LLVM_CLANG_LIB_SEMA_SEMALIFETIMESAFETY_H

#include "SafeCState.h"
#include "SemaSafeCXX.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeAnnotations.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeSafety.h"
#include "clang/Basic/DiagnosticSema.h"
#include "clang/Basic/DiagnosticUtils.h"
#include "clang/Lex/Lexer.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Sema/Sema.h"
#include <string>

namespace clang::lifetimes {

inline bool ShouldCheckSafety(Sema &S, const Decl *D) {
  DiagnosticsEngine &Diags = S.getDiagnostics();
  constexpr unsigned DiagIDs[] = {
      diag::warn_lifetime_safety_use_after_scope,
      diag::warn_lifetime_safety_use_after_scope_moved,
      diag::warn_lifetime_safety_use_after_free,
      diag::warn_lifetime_safety_return_stack_addr,
      diag::warn_lifetime_safety_return_stack_addr_moved,
      diag::warn_lifetime_safety_invalidation,
      diag::warn_lifetime_safety_dangling_field,
      diag::warn_lifetime_safety_dangling_field_moved,
      diag::warn_lifetime_safety_dangling_field_lambda_capture,
      diag::warn_lifetime_safety_dangling_global,
      diag::warn_lifetime_safety_dangling_global_moved,
      diag::warn_lifetime_safety_dangling_global_in_main,
      diag::warn_lifetime_safety_invalidated_field,
      diag::warn_lifetime_safety_invalidated_global};
  // Don't enable this via -Weverything - see rdar://190623069.
  for (unsigned DiagID : DiagIDs)
    if (IsDiagEnabledExcludingWeverything(Diags, DiagID, D->getBeginLoc()))
      return true;
  return false;
}

inline bool ShouldCheckNoescapeViolations(Sema &S, const Decl *D) {
  // Don't enable this via -Weverything - see rdar://190623069.
  return IsDiagEnabledExcludingWeverything(
      S.getDiagnostics(), diag::warn_lifetime_safety_noescape_escapes,
      D->getBeginLoc());
}

inline bool ShouldCheckLifetimeboundViolations(Sema &S, const Decl *D) {
  // Don't enable this via -Weverything - see rdar://190623069.
  return IsDiagEnabledExcludingWeverything(
      S.getDiagnostics(), diag::warn_lifetime_safety_lifetimebound_violation,
      D->getBeginLoc());
}

inline bool ShouldCheckCaptureByViolations(Sema &S, const Decl *D) {
  return !S.getDiagnostics().isIgnored(
      diag::warn_lifetime_safety_capture_by_violation, D->getBeginLoc());
}

inline bool ShouldCheckMisplacedLifetimebound(Sema &S, const Decl *D) {
  DiagnosticsEngine &Diags = S.getDiagnostics();
  constexpr unsigned DiagIDs[] = {
      diag::warn_lifetime_safety_cross_tu_misplaced_lifetimebound,
      diag::warn_lifetime_safety_intra_tu_misplaced_lifetimebound};
  // Don't enable this via -Weverything - see rdar://190623069.
  for (unsigned DiagID : DiagIDs)
    if (IsDiagEnabledExcludingWeverything(Diags, DiagID, D->getBeginLoc()))
      return true;
  return false;
}

inline bool ShouldCheckInapplicableLifetimebound(Sema &S, const Decl *D) {
  // Don't enable this via -Weverything - see rdar://190623069.
  return IsDiagEnabledExcludingWeverything(
      S.getDiagnostics(), diag::warn_lifetime_safety_inapplicable_lifetimebound,
      D->getBeginLoc());
}

inline bool ShouldCheckFieldOriginEscape(Sema &S, const Decl *D) {
  // Don't enable this via -Weverything - see rdar://190623069.
  return IsDiagEnabledExcludingWeverything(
      S.getDiagnostics(), diag::warn_lifetime_safety_field_origin_escape,
      D->getBeginLoc());
}

inline bool ShouldCheckDestructorUses(Sema &S, const Decl *D) {
  DiagnosticsEngine &Diags = S.getDiagnostics();
  constexpr unsigned DiagIDs[] = {
      diag::warn_lifetime_safety_destructor_use_after_scope,
      diag::warn_lifetime_safety_destructor_use_after_invalidation};
  for (unsigned DiagID : DiagIDs)
    if (!Diags.isIgnored(DiagID, D->getBeginLoc()))
      return true;
  return false;
}

inline bool ShouldSuggestLifetimeAnnotations(Sema &S, const Decl *D) {
  DiagnosticsEngine &Diags = S.getDiagnostics();
  constexpr unsigned DiagIDs[] = {
      diag::warn_lifetime_safety_intra_tu_param_suggestion,
      diag::warn_lifetime_safety_cross_tu_param_suggestion,
      diag::warn_lifetime_safety_intra_tu_ctor_param_suggestion,
      diag::warn_lifetime_safety_cross_tu_ctor_param_suggestion,
      diag::warn_lifetime_safety_intra_tu_this_suggestion,
      diag::warn_lifetime_safety_cross_tu_this_suggestion};
  // Don't enable these via -Weverything - see rdar://190709787.
  for (unsigned DiagID : DiagIDs) {
    if (IsDiagEnabledExcludingWeverything(Diags, DiagID, D->getBeginLoc()))
      return true;
  }
  return false;
}

inline bool IsLifetimeSafetyEnabled(Sema &S, const Decl *D) {
  // TODO: Enable ObjectiveC later when we know it's stable enough.
  if (S.getLangOpts().ObjC)
    return false;

  // Safe C has its own ownership checker, which needs no hints from this one.
  if (S.getLangOpts().SafeC)
    return false;

  // Safe C++ is checked by this analysis, per function.
  if (S.getLangOpts().SafeCXX)
    return !isa<TranslationUnitDecl>(D);

  // TODO: Default this flag to on in the future.
  if (!S.getLangOpts().CPlusPlus && !S.getLangOpts().EnableLifetimeSafetyInC)
    return false;

  // Translation-unit mode: whole-program analysis runs once on TU.
  // Individual function analysis is disabled when TU mode is enabled.
  if (S.getLangOpts().EnableLifetimeSafetyTUAnalysis)
    return isa<TranslationUnitDecl>(D);

  // Per-function mode: analysis runs on each function/method individually.
  // Skip TU-level calls when per-function mode is enabled.
  if (isa<TranslationUnitDecl>(D))
    return false;

  // Enable per-function mode via debug flag or specific diagnostics.
  if (S.getLangOpts().DebugRunLifetimeSafety)
    return true;

  return ShouldCheckSafety(S, D) || ShouldCheckNoescapeViolations(S, D) ||
         ShouldCheckLifetimeboundViolations(S, D) ||
         ShouldCheckCaptureByViolations(S, D) ||
         ShouldCheckMisplacedLifetimebound(S, D) ||
         ShouldCheckInapplicableLifetimebound(S, D) ||
         ShouldCheckFieldOriginEscape(S, D) ||
         ShouldCheckDestructorUses(S, D) ||
         ShouldSuggestLifetimeAnnotations(S, D);
}

inline LifetimeSafetyOpts GetLifetimeSafetyOpts(Sema &S, const Decl *D) {
  LifetimeSafetyOpts LSOpts;
  LSOpts.MaxCFGBlocks = S.getLangOpts().LifetimeSafetyMaxCFGBlocks;
  LSOpts.SuggestAnnotations = ShouldSuggestLifetimeAnnotations(S, D);
  LSOpts.CheckNoescapeViolations = ShouldCheckNoescapeViolations(S, D);
  LSOpts.CheckLifetimeboundViolations =
      ShouldCheckLifetimeboundViolations(S, D);
  LSOpts.CheckMisplacedLifetimebound = ShouldCheckMisplacedLifetimebound(S, D);
  LSOpts.CheckInapplicableLifetimebound =
      ShouldCheckInapplicableLifetimebound(S, D);
  LSOpts.CheckFieldOriginEscape = ShouldCheckFieldOriginEscape(S, D);
  LSOpts.CheckDestructorUses = ShouldCheckDestructorUses(S, D);
  LSOpts.CheckCaptureByViolations = ShouldCheckCaptureByViolations(S, D);
  return LSOpts;
}

class LifetimeSafetySemaHelperImpl final : public LifetimeSafetySemaHelper {

public:
  LifetimeSafetySemaHelperImpl(Sema &S) : S(S) {}

  void noteSafeCXXInferredLifetimeBound(const ParmVarDecl *PVD) override {
    S.safeC().SafeCXXInferredLifetimeBound.insert(PVD);
  }

  void reportSafeCXXCall(const Expr *Arg, unsigned Which) override {
    if (Which == 0)
      return SafeCXXRefuse(S, Arg->getExprLoc(), SafeCXXRule::ArgumentOverlap,
                           {argText(Arg), ""});
    reportSafeCXXAt(Arg->getExprLoc(), Which);
  }

  // The argument as written, quoted, or "this argument" when it is long or
  // comes from a macro.
  std::string argText(const Expr *E) {
    const Expr *Src = E->IgnoreUnlessSpelledInSource();
    if (Src->getBeginLoc().isMacroID() || Src->getEndLoc().isMacroID())
      return "this argument";
    StringRef T = Lexer::getSourceText(
        CharSourceRange::getTokenRange(Src->getSourceRange()),
        S.getSourceManager(), S.getLangOpts());
    if (T.empty() || T.size() > 40 || T.contains('\n'))
      return "this argument";
    return ("'" + T + "'").str();
  }

  void reportSafeCXXOverlap(const Expr *Arg, const Expr *Other,
                            const Expr *Call) override {
    std::string Hint = elementOverlapHint(Arg, Other);
    if (!Hint.empty())
      return SafeCXXRefuse(S, Arg->getExprLoc(), SafeCXXRule::ArgumentOverlap,
                           {argText(Arg), Hint});
    SourceLocation DeclLoc;
    std::string Sig;
    std::string Names =
        SafeCXXConstParamsFix(S, Call, {Arg, Other}, Sig, DeclLoc);
    if (Names.empty())
      return reportSafeCXXCall(Arg, 0);
    // The const fix is the second note in SafeCXXErrors.def; it goes at the
    // declaration to change.
    SafeCXXRefuse(S, Arg->getExprLoc(), SafeCXXRule::ArgumentOverlap,
                  {argText(Arg), "", Names, Sig}, {SourceLocation(), DeclLoc});
  }

  // The container variable or field E names, if E is c[i], c.at(i),
  // c.front() or c.back() on a std container c.
  static const ValueDecl *containerOfElement(const Expr *E, bool &IsBack) {
    const Expr *Obj = nullptr;
    const CXXMethodDecl *MD = nullptr;
    if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(E)) {
      if (OC->getOperator() == OO_Subscript && OC->getNumArgs() == 2) {
        Obj = OC->getArg(0);
        MD = dyn_cast_or_null<CXXMethodDecl>(OC->getDirectCallee());
      }
    } else if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E)) {
      MD = MC->getMethodDecl();
      if (MD && MD->getIdentifier() &&
          llvm::is_contained({"at", "front", "back"}, MD->getName())) {
        Obj = MC->getImplicitObjectArgument();
        IsBack = MD->getName() == "back";
      }
    }
    if (!Obj || !MD || !isInStd(MD))
      return nullptr;
    Obj = Obj->IgnoreParenImpCasts();
    if (const auto *DRE = dyn_cast<DeclRefExpr>(Obj))
      return DRE->getDecl();
    if (const auto *ME = dyn_cast<MemberExpr>(Obj);
        ME && isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()))
      return ME->getMemberDecl();
    return nullptr;
  }

  // v[0] = v[1] and v[i] = std::move(v.back()) are refused because the two
  // arguments borrow the same container. Name the rewrite that copies or
  // moves the element out first.
  std::string elementOverlapHint(const Expr *Arg, const Expr *Other) {
    const Expr *Src = Arg->IgnoreUnlessSpelledInSource();
    const auto *Move = dyn_cast<CallExpr>(Src);
    bool Moved = Move && Move->isCallToStdMove() && Move->getNumArgs() == 1;
    const Expr *Elem =
        Moved ? Move->getArg(0)->IgnoreUnlessSpelledInSource() : Src;
    bool IsBack = false, OtherBack = false;
    const ValueDecl *C = containerOfElement(Elem, IsBack);
    if (!C ||
        C != containerOfElement(Other->IgnoreUnlessSpelledInSource(),
                                OtherBack))
      return {};
    const SourceManager &SM = S.getSourceManager();
    auto Text = [&](const Expr *E) {
      if (E->getBeginLoc().isMacroID() || E->getEndLoc().isMacroID())
        return StringRef();
      return Lexer::getSourceText(
          CharSourceRange::getTokenRange(E->getSourceRange()), SM,
          S.getLangOpts());
    };
    StringRef ArgText = Text(Src), ElemText = Text(Elem);
    PrintingPolicy PP = S.getASTContext().getPrintingPolicy();
    PP.SuppressTagKeyword = true;
    std::string Ty = Elem->getType()
                         .getNonReferenceType()
                         .getCanonicalType()
                         .getUnqualifiedType()
                         .getAsString(PP);
    if (ArgText.empty() || ElemText.empty())
      return Moved ? "move the element into a local variable first and use "
                     "the local in its place"
                   : "copy the element into a temporary first";
    if (!Moved)
      return ("copy the element into a temporary first: write '" + Ty + "(" +
              ArgText + ")' instead")
          .str();
    StringRef Local = IsBack ? "last" : "elem";
    return ("move the element into a local variable first: write '" + Ty +
            " " + Local + " = " + ArgText +
            ";' before this statement and use 'std::move(" + Local +
            ")' in its place")
        .str();
  }

  void reportSafeCXXAt(SourceLocation Loc, unsigned Which) override {
    // Indexed by the analysis's report kind (reportSafeCXXCall's Which).
    static const SafeCXXRule Rules[] = {
        SafeCXXRule::ArgumentOverlap,
        SafeCXXRule::IteratorFromOtherContainer,
        SafeCXXRule::IteratorRangeSplit,
        SafeCXXRule::CallChangesBorrowed,
        SafeCXXRule::ViewMethodReturnsSelf,
        SafeCXXRule::ViewParamObjectReturned,
        SafeCXXRule::ViewFieldPointsIntoSelf,
        SafeCXXRule::LifetimeFieldUnbound,
        SafeCXXRule::ReturnUnbound,
        SafeCXXRule::DropOrder,
        SafeCXXRule::ViewOverlapsInContainer,
        SafeCXXRule::ViewContainerBulkFill,
        SafeCXXRule::CaptureByUnnamedBorrow};
    if (Rules[Which] == SafeCXXRule::ArgumentOverlap)
      return SafeCXXRefuse(S, Loc, Rules[Which], {"this argument", ""});
    SafeCXXRefuse(S, Loc, Rules[Which]);
  }

  void reportUseAfterScope(const Expr *IssueExpr, const UseSite &Use,
                           const Expr *MovedExpr, SourceLocation FreeLoc,
                           llvm::ArrayRef<const Expr *> ExprChain,
                           bool EndedByHandler = false) override {
    unsigned DiagID;
    if (Use.getKind() == UseKind::Destructor)
      DiagID = diag::warn_lifetime_safety_destructor_use_after_scope;
    else
      DiagID = MovedExpr ? diag::warn_lifetime_safety_use_after_scope_moved
                         : diag::warn_lifetime_safety_use_after_scope;

    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, IssueExpr->getExprLoc()))
      return;

    std::string DestroyedSubject = getDiagSubjectDescription(IssueExpr);

    S.Diag(IssueExpr->getExprLoc(), DiagID)
        << DestroyedSubject << IssueExpr->getSourceRange();
    if (MovedExpr)
      S.Diag(MovedExpr->getExprLoc(), diag::note_lifetime_safety_moved_here)
          << MovedExpr->getSourceRange();
    if (EndedByHandler)
      S.Diag(FreeLoc, diag::note_safe_cxx_borrow_ended_by_handler);
    else
      S.Diag(FreeLoc, diag::note_lifetime_safety_destroyed_here)
          << DestroyedSubject;
    reportAliasingChain(ExprChain);
    reportUseNote(Use);
  }

  void reportUseAfterReturn(const Expr *IssueExpr, const Expr *ReturnExpr,
                            const Expr *MovedExpr,
                            llvm::ArrayRef<const Expr *> ExprChain) override {
    unsigned DiagID = MovedExpr
                          ? diag::warn_lifetime_safety_return_stack_addr_moved
                          : diag::warn_lifetime_safety_return_stack_addr;
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, IssueExpr->getExprLoc()))
      return;

    S.Diag(IssueExpr->getExprLoc(), DiagID)
        << getDiagSubjectDescription(IssueExpr) << IssueExpr->getSourceRange();

    if (MovedExpr)
      S.Diag(MovedExpr->getExprLoc(), diag::note_lifetime_safety_moved_here)
          << MovedExpr->getSourceRange();
    reportAliasingChain(ExprChain);
    S.Diag(ReturnExpr->getExprLoc(), diag::note_lifetime_safety_returned_here)
        << ReturnExpr->getSourceRange();
  }

  void reportDanglingField(const Expr *IssueExpr,
                           const FieldDecl *DanglingField,
                           const Expr *MovedExpr, bool IsCapturedByLambda,
                           SourceLocation ExpiryLoc,
                           llvm::ArrayRef<const Expr *> ExprChain) override {
    unsigned DiagID =
        IsCapturedByLambda
            ? diag::warn_lifetime_safety_dangling_field_lambda_capture
            : (MovedExpr ? diag::warn_lifetime_safety_dangling_field_moved
                         : diag::warn_lifetime_safety_dangling_field);
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, IssueExpr->getExprLoc()))
      return;

    S.Diag(IssueExpr->getExprLoc(), DiagID)
        << getDiagSubjectDescription(IssueExpr)
        << getDiagSubjectDescription(DanglingField)
        << IssueExpr->getSourceRange();
    if (MovedExpr)
      S.Diag(MovedExpr->getExprLoc(), diag::note_lifetime_safety_moved_here)
          << MovedExpr->getSourceRange();
    reportAliasingChain(ExprChain);
    S.Diag(DanglingField->getLocation(),
           diag::note_lifetime_safety_dangling_field_here)
        << DanglingField->getEndLoc();
  }

  void reportDanglingGlobal(const Expr *IssueExpr,
                            const VarDecl *DanglingGlobal,
                            const Expr *MovedExpr, SourceLocation ExpiryLoc,
                            llvm::ArrayRef<const Expr *> ExprChain,
                            bool IsMain = false) override {
    unsigned DiagID;
    if (IsMain) {
      DiagID = MovedExpr ? diag::warn_lifetime_safety_dangling_global_moved
                         : diag::warn_lifetime_safety_dangling_global_in_main;
    } else {
      DiagID = MovedExpr ? diag::warn_lifetime_safety_dangling_global_moved
                         : diag::warn_lifetime_safety_dangling_global;
    }
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, IssueExpr->getExprLoc()))
      return;

    S.Diag(IssueExpr->getExprLoc(), DiagID)
        << getDiagSubjectDescription(IssueExpr)
        << getDiagSubjectDescription(DanglingGlobal)
        << IssueExpr->getSourceRange();
    if (MovedExpr)
      S.Diag(MovedExpr->getExprLoc(), diag::note_lifetime_safety_moved_here)
          << MovedExpr->getSourceRange();
    reportAliasingChain(ExprChain);
    if (DanglingGlobal->isStaticLocal() || DanglingGlobal->isStaticDataMember())
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_static_here)
          << DanglingGlobal->getEndLoc();
    else
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_global_here)
          << DanglingGlobal->getEndLoc();
  }

  void
  reportUseAfterInvalidation(const Expr *IssueExpr, const UseSite &Use,
                             const Expr *InvalidationExpr,
                             llvm::ArrayRef<const Expr *> ExprChain) override {
    reportUseAfterInvalidationImpl(
        IssueExpr->getExprLoc(), IssueExpr->getSourceRange(),
        getDiagSubjectDescription(IssueExpr), InvalidationExpr, ExprChain, Use,
        getShortSubject(IssueExpr));
  }
  void
  reportUseAfterInvalidation(const ParmVarDecl *PVD, const UseSite &Use,
                             const Expr *InvalidationExpr,
                             llvm::ArrayRef<const Expr *> ExprChain) override {
    reportUseAfterInvalidationImpl(
        PVD->getSourceRange().getBegin(), PVD->getSourceRange(),
        getDiagSubjectDescription(PVD), InvalidationExpr, ExprChain, Use,
        "'" + PVD->getNameAsString() + "'");
  }

  void reportInvalidatedField(const Expr *IssueExpr,
                              const FieldDecl *DanglingField,
                              const Expr *InvalidationExpr,
                              llvm::ArrayRef<const Expr *> ExprChain) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_invalidated_field,
            IssueExpr->getExprLoc()))
      return;
    std::string InvalidatedSubject = getDiagSubjectDescription(IssueExpr);
    S.Diag(IssueExpr->getExprLoc(),
           diag::warn_lifetime_safety_invalidated_field)
        << InvalidatedSubject << getDiagSubjectDescription(DanglingField)
        << IssueExpr->getSourceRange();
    reportInvalidationSite(InvalidationExpr, InvalidatedSubject);
    reportAliasingChain(ExprChain);
    S.Diag(DanglingField->getLocation(),
           diag::note_lifetime_safety_dangling_field_here)
        << DanglingField->getEndLoc();
  }

  void reportInvalidatedField(const ParmVarDecl *PVD,
                              const FieldDecl *DanglingField,
                              const Expr *InvalidationExpr,
                              llvm::ArrayRef<const Expr *> ExprChain) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_invalidated_field,
            PVD->getSourceRange().getBegin()))
      return;
    std::string InvalidatedSubject = getDiagSubjectDescription(PVD);
    S.Diag(PVD->getSourceRange().getBegin(),
           diag::warn_lifetime_safety_invalidated_field)
        << InvalidatedSubject << getDiagSubjectDescription(DanglingField)
        << PVD->getSourceRange();
    reportInvalidationSite(InvalidationExpr, InvalidatedSubject);
    reportAliasingChain(ExprChain);
    S.Diag(DanglingField->getLocation(),
           diag::note_lifetime_safety_dangling_field_here)
        << DanglingField->getEndLoc();
  }

  void
  reportInvalidatedGlobal(const Expr *IssueExpr, const VarDecl *DanglingGlobal,
                          const Expr *InvalidationExpr,
                          llvm::ArrayRef<const Expr *> ExprChain) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_invalidated_global,
            IssueExpr->getExprLoc()))
      return;
    std::string InvalidatedSubject = getDiagSubjectDescription(IssueExpr);
    S.Diag(IssueExpr->getExprLoc(),
           diag::warn_lifetime_safety_invalidated_global)
        << InvalidatedSubject << getDiagSubjectDescription(DanglingGlobal)
        << IssueExpr->getSourceRange();
    reportInvalidationSite(InvalidationExpr, InvalidatedSubject);
    reportAliasingChain(ExprChain);
    if (DanglingGlobal->isStaticLocal() || DanglingGlobal->isStaticDataMember())
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_static_here)
          << DanglingGlobal->getEndLoc();
    else
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_global_here)
          << DanglingGlobal->getEndLoc();
  }

  void
  reportInvalidatedGlobal(const ParmVarDecl *PVD, const VarDecl *DanglingGlobal,
                          const Expr *InvalidationExpr,
                          llvm::ArrayRef<const Expr *> ExprChain) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_invalidated_global,
            PVD->getSourceRange().getBegin()))
      return;
    std::string InvalidatedSubject = getDiagSubjectDescription(PVD);
    S.Diag(PVD->getSourceRange().getBegin(),
           diag::warn_lifetime_safety_invalidated_global)
        << InvalidatedSubject << getDiagSubjectDescription(DanglingGlobal)
        << PVD->getSourceRange();
    reportInvalidationSite(InvalidationExpr, InvalidatedSubject);
    reportAliasingChain(ExprChain);
    if (DanglingGlobal->isStaticLocal() || DanglingGlobal->isStaticDataMember())
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_static_here)
          << DanglingGlobal->getEndLoc();
    else
      S.Diag(DanglingGlobal->getLocation(),
             diag::note_lifetime_safety_dangling_global_here)
          << DanglingGlobal->getEndLoc();
  }

  void suggestLifetimeboundToParmVar(WarningScope Scope,
                                     const ParmVarDecl *ParmToAnnotate,
                                     EscapingTarget Target) override {
    unsigned DiagID;
    if (isa<CXXConstructorDecl>(ParmToAnnotate->getDeclContext()))
      DiagID = (Scope == WarningScope::CrossTU)
                   ? diag::warn_lifetime_safety_cross_tu_ctor_param_suggestion
                   : diag::warn_lifetime_safety_intra_tu_ctor_param_suggestion;
    else
      DiagID = (Scope == WarningScope::CrossTU)
                   ? diag::warn_lifetime_safety_cross_tu_param_suggestion
                   : diag::warn_lifetime_safety_intra_tu_param_suggestion;

    auto [InsertionPoint, FixItText] = getLifetimeBoundFixIt(ParmToAnnotate);
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, InsertionPoint))
      return;

    S.Diag(InsertionPoint, DiagID)
        << ParmToAnnotate->getSourceRange()
        << FixItHint::CreateInsertion(InsertionPoint, FixItText);

    if (const auto *EscapeExpr = dyn_cast<const Expr *>(Target))
      S.Diag(EscapeExpr->getBeginLoc(),
             diag::note_lifetime_safety_suggestion_returned_here)
          << EscapeExpr->getSourceRange();
    else if (const auto *EscapeField = dyn_cast<const FieldDecl *>(Target))
      S.Diag(EscapeField->getLocation(),
             diag::note_lifetime_safety_escapes_to_field_here)
          << EscapeField->getSourceRange();
    // Safe C++ infers the contract of an internal function from its body;
    // only a function other files may call needs the annotation.
    if (const auto *Fn = dyn_cast<FunctionDecl>(ParmToAnnotate->getDeclContext());
        S.getLangOpts().SafeCXX && Fn && Fn->isExternallyVisible() &&
        !isa<CXXMethodDecl>(Fn) && isa<const Expr *>(Target))
      S.Diag(Fn->getLocation(), diag::note_safe_cxx_make_internal_to_infer);
  }

  void reportLifetimeboundViolation(
      const ParmVarDecl *ParmWithLifetimebound) override {
    const auto *Attr = ParmWithLifetimebound->getAttr<LifetimeBoundAttr>();
    StringRef ParamName = ParmWithLifetimebound->getName();
    bool HasName = ParamName.size() > 0;
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_lifetimebound_violation,
            Attr->getLocation()))
      return;
    S.Diag(Attr->getLocation(),
           diag::warn_lifetime_safety_lifetimebound_violation)
        << HasName << ParamName << Attr->getRange();
  }

  void reportLifetimeboundViolation(
      const CXXMethodDecl *MDWithLifetimebound) override {
    const auto *Attr =
        getImplicitObjectParamLifetimeBoundAttr(MDWithLifetimebound);
    assert(Attr && "Expected lifetimebound attribute");
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_lifetimebound_violation,
            Attr->getLocation()))
      return;
    S.Diag(Attr->getLocation(),
           diag::warn_lifetime_safety_lifetimebound_violation)
        << 2 << "" << Attr->getRange();
  }

  /// Returns the name of \p CapturingParam on the declaration where \p Attr of
  /// \p PVD is written, as the attribute's parameter names refer to that
  /// declaration.
  static StringRef getCapturerName(const ParmVarDecl *PVD,
                                   const LifetimeCaptureByAttr *Attr,
                                   const ParmVarDecl *CapturingParam) {
    if (!CapturingParam)
      return "";
    const auto *Fn = cast<FunctionDecl>(PVD->getDeclContext());
    for (const FunctionDecl *Redecl : Fn->redecls()) {
      const ParmVarDecl *P = Redecl->getParamDecl(PVD->getFunctionScopeIndex());
      if (llvm::any_of(P->specific_attrs<LifetimeCaptureByAttr>(),
                       [&](const LifetimeCaptureByAttr *A) {
                         return !A->isInherited() &&
                                A->getLocation() == Attr->getLocation();
                       })) {
        StringRef Name =
            Redecl->getParamDecl(CapturingParam->getFunctionScopeIndex())
                ->getName();
        if (!Name.empty())
          return Name;
        break;
      }
    }
    return CapturingParam->getName();
  }

  void reportCaptureByViolation(const ParmVarDecl *PVD,
                                const LifetimeCaptureByAttr *Attr,
                                int CapturerIdx,
                                const ValueDecl *CapturedBy) override {
    assert(!Attr->isImplicit() && "only written attributes are verified");
    const auto *CapturingParam = dyn_cast_if_present<ParmVarDecl>(CapturedBy);
    assert((CapturingParam || CapturerIdx == LifetimeCaptureByAttr::This ||
            CapturerIdx == LifetimeCaptureByAttr::Global) &&
           "only this, global and parameter capturers are verified");
    // The capturer kinds of warn_lifetime_safety_capture_by_violation.
    enum CapturerKind { CapturedByThis, CapturedByGlobal, CapturedByParam };
    CapturerKind Kind = CapturedByThis;
    if (CapturingParam)
      Kind = CapturedByParam;
    else if (CapturerIdx == LifetimeCaptureByAttr::Global)
      Kind = CapturedByGlobal;
    S.Diag(Attr->getLocation(), diag::warn_lifetime_safety_capture_by_violation)
        << PVD << Kind << getCapturerName(PVD, Attr, CapturingParam)
        << Attr->getRange();
    if (!CapturedBy)
      return;
    unsigned NoteID = diag::note_lifetime_safety_escapes_to_global_here;
    if (CapturingParam)
      NoteID = diag::note_lifetime_safety_escapes_to_param_here;
    else if (isa<FieldDecl>(CapturedBy))
      NoteID = diag::note_lifetime_safety_escapes_to_field_here;
    else if (const auto *VD = cast<VarDecl>(CapturedBy);
             VD->isStaticLocal() || VD->isStaticDataMember())
      NoteID = diag::note_lifetime_safety_escapes_to_static_storage_here;
    S.Diag(CapturedBy->getLocation(), NoteID) << CapturedBy->getEndLoc();
  }

  void reportMisplacedLifetimebound(WarningScope Scope,
                                    const CXXMethodDecl *FDef,
                                    const CXXMethodDecl *FDecl) override {
    const auto *Attr = getDirectImplicitObjectLifetimeBoundAttr(FDef);
    assert(Attr && "Expected lifetimebound attribute");
    unsigned DiagID =
        Scope == WarningScope::CrossTU
            ? diag::warn_lifetime_safety_cross_tu_misplaced_lifetimebound
            : diag::warn_lifetime_safety_intra_tu_misplaced_lifetimebound;
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, FDecl->getLocation()))
      return;

    auto [InsertionPoint, FixItText] = getLifetimeBoundFixIt(FDecl);

    // Do not emit fix-its in macros or at invalid locations.
    bool IsMacro =
        FDecl->getBeginLoc().isMacroID() || InsertionPoint.isMacroID();

    if (IsMacro || InsertionPoint.isInvalid())
      S.Diag(FDecl->getLocation(), DiagID);
    else
      S.Diag(InsertionPoint, DiagID)
          << FixItHint::CreateInsertion(InsertionPoint, FixItText);

    S.Diag(Attr->getLocation(), diag::note_lifetime_safety_lifetimebound_here)
        << Attr->getRange();
  }

  void reportMisplacedLifetimebound(WarningScope Scope,
                                    const ParmVarDecl *PVDDef,
                                    const ParmVarDecl *PVDDecl) override {

    const auto *Attr = PVDDef->getAttr<LifetimeBoundAttr>();
    assert(Attr && "Expected lifetimebound attribute");
    unsigned DiagID =
        Scope == WarningScope::CrossTU
            ? diag::warn_lifetime_safety_cross_tu_misplaced_lifetimebound
            : diag::warn_lifetime_safety_intra_tu_misplaced_lifetimebound;
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, PVDDecl->getBeginLoc()))
      return;

    auto [InsertionPoint, FixItText] = getLifetimeBoundFixIt(PVDDecl);

    // Do not emit fix-its in macros or at invalid locations.
    bool IsMacro =
        PVDDecl->getBeginLoc().isMacroID() || InsertionPoint.isMacroID();

    if (IsMacro || InsertionPoint.isInvalid())
      S.Diag(PVDDecl->getBeginLoc(), DiagID) << PVDDecl->getSourceRange();
    else
      S.Diag(InsertionPoint, DiagID)
          << PVDDecl->getSourceRange()
          << FixItHint::CreateInsertion(InsertionPoint, FixItText);

    S.Diag(Attr->getLocation(), diag::note_lifetime_safety_lifetimebound_here)
        << Attr->getRange();
  }

  void reportInapplicableLifetimebound(const ParmVarDecl *PVD) override {
    assert(PVD->hasAttr<LifetimeBoundAttr>() &&
           "Expected parameter to have lifetimebound attribute");
    const auto *Attr = PVD->getAttr<LifetimeBoundAttr>();
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_inapplicable_lifetimebound,
            Attr->getLocation()))
      return;
    S.Diag(Attr->getLocation(),
           diag::warn_lifetime_safety_inapplicable_lifetimebound)
        << PVD->getType() << Attr->getRange();
  }

  void suggestLifetimeboundToImplicitThis(WarningScope Scope,
                                          const CXXMethodDecl *MD,
                                          const Expr *EscapeExpr) override {
    unsigned DiagID = (Scope == WarningScope::CrossTU)
                          ? diag::warn_lifetime_safety_cross_tu_this_suggestion
                          : diag::warn_lifetime_safety_intra_tu_this_suggestion;

    auto [InsertionPoint, FixItText] = getLifetimeBoundFixIt(MD);
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(DiagID, InsertionPoint))
      return;

    S.Diag(InsertionPoint, DiagID)
        << MD->getNameInfo().getSourceRange()
        << FixItHint::CreateInsertion(InsertionPoint, FixItText);

    S.Diag(EscapeExpr->getBeginLoc(),
           diag::note_lifetime_safety_suggestion_returned_here)
        << EscapeExpr->getSourceRange();
  }

  void reportFieldOriginEscape(const CXXMethodDecl *MD, const FieldDecl *FD,
                               const Expr *EscapeExpr) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_field_origin_escape, MD->getLocation()))
      return;
    std::string FieldDesc = getDiagSubjectDescription(FD);
    S.Diag(MD->getLocation(), diag::warn_lifetime_safety_field_origin_escape)
        << FieldDesc << MD->getNameInfo().getSourceRange();

    S.Diag(EscapeExpr->getBeginLoc(), diag::note_lifetime_safety_returned_here)
        << EscapeExpr->getSourceRange();

    // A raw pointer field may own its storage (e.g., Vector::data()).
    if (FD->getType()->isPointerType())
      S.Diag(FD->getLocation(),
             diag::note_lifetime_safety_owned_field_suggestion)
          << FieldDesc << FD->getSourceRange();
  }

  void reportNoescapeViolation(const ParmVarDecl *ParmWithNoescape,
                               const Expr *EscapeExpr) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_noescape_escapes,
            ParmWithNoescape->getBeginLoc()))
      return;
    S.Diag(ParmWithNoescape->getBeginLoc(),
           diag::warn_lifetime_safety_noescape_escapes)
        << ParmWithNoescape->getSourceRange();

    S.Diag(EscapeExpr->getBeginLoc(),
           diag::note_lifetime_safety_suggestion_returned_here)
        << EscapeExpr->getSourceRange();
  }

  void reportNoescapeViolation(const ParmVarDecl *ParmWithNoescape,
                               const FieldDecl *EscapeField) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_noescape_escapes,
            ParmWithNoescape->getBeginLoc()))
      return;
    S.Diag(ParmWithNoescape->getBeginLoc(),
           diag::warn_lifetime_safety_noescape_escapes)
        << ParmWithNoescape->getSourceRange();

    S.Diag(EscapeField->getLocation(),
           diag::note_lifetime_safety_escapes_to_field_here)
        << EscapeField->getEndLoc();
  }

  void reportNoescapeViolation(const ParmVarDecl *ParmWithNoescape,
                               const VarDecl *EscapeGlobal) override {
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(
            diag::warn_lifetime_safety_noescape_escapes,
            ParmWithNoescape->getBeginLoc()))
      return;
    S.Diag(ParmWithNoescape->getBeginLoc(),
           diag::warn_lifetime_safety_noescape_escapes)
        << ParmWithNoescape->getSourceRange();
    if (EscapeGlobal->isStaticLocal() || EscapeGlobal->isStaticDataMember())
      S.Diag(EscapeGlobal->getLocation(),
             diag::note_lifetime_safety_escapes_to_static_storage_here)
          << EscapeGlobal->getEndLoc();
    else
      S.Diag(EscapeGlobal->getLocation(),
             diag::note_lifetime_safety_escapes_to_global_here)
          << EscapeGlobal->getEndLoc();
  }

  void reportNoescapeViolation(const ParmVarDecl *ParmWithNoescape,
                               const CXXMethodDecl *EscapeMethod) override {
    S.Diag(ParmWithNoescape->getBeginLoc(),
           diag::warn_lifetime_safety_noescape_escapes)
        << ParmWithNoescape->getSourceRange();
    S.Diag(EscapeMethod->getLocation(),
           diag::note_lifetime_safety_escapes_to_object_here);
  }

  void addLifetimeBoundToImplicitThis(const CXXMethodDecl *MD) override {
    S.addLifetimeBoundToImplicitThis(const_cast<CXXMethodDecl *>(MD));
  }

private:
  // Returns true if the expression frees memory: a `delete` expression or a
  // call to a freeing function (e.g. annotated with `ownership_takes`).
  static bool isFreeingExpr(const Expr *InvalidationExpr) {
    if (isa<CXXDeleteExpr>(InvalidationExpr))
      return true;
    const FunctionDecl *FD = FunctionCallInfo(InvalidationExpr).FD;
    return FD && isFreeingFunction(*FD);
  }

  struct LifetimeBoundMacroCache {
    bool IsBuilt = false;
    SmallVector<const IdentifierInfo *> Candidates;
  };

  void buildLifetimeBoundMacroCache(LifetimeBoundMacroCache &Cache,
                                    ArrayRef<TokenValue> Tokens) {
    if (Cache.IsBuilt)
      return;

    const Preprocessor &PP = S.getPreprocessor();
    // Collect macro names that were ever defined as a lifetimebound attribute.
    for (const auto &M : PP.macros()) {
      const IdentifierInfo *II = M.first;
      const MacroDirective *MD = PP.getLocalMacroDirectiveHistory(II);
      if (!MD)
        continue;

      // Include earlier matching definitions to handle redefinitions.
      for (MacroDirective::DefInfo Def = MD->getDefinition(); Def;
           Def = Def.getPreviousDefinition()) {
        const MacroInfo *MI = Def.getMacroInfo();
        if (MI->isObjectLike() && Tokens.size() == MI->getNumTokens() &&
            std::equal(Tokens.begin(), Tokens.end(), MI->tokens_begin())) {
          Cache.Candidates.push_back(II);
          break;
        }
      }
    }
    Cache.IsBuilt = true;
  }

  StringRef getLastCachedMacroWithSpelling(SourceLocation Loc,
                                           llvm::ArrayRef<TokenValue> Tokens,
                                           LifetimeBoundMacroCache &Cache) {
    if (Loc.isInvalid())
      return {};

    buildLifetimeBoundMacroCache(Cache, Tokens);

    const Preprocessor &PP = S.getPreprocessor();
    const SourceManager &SM = S.getSourceManager();
    SourceLocation BestLocation;
    StringRef BestSpelling;
    for (const IdentifierInfo *II : Cache.Candidates) {
      const MacroDirective *MD = PP.getLocalMacroDirectiveHistory(II);
      const MacroDirective::DefInfo Def = MD->findDirectiveAtLoc(Loc, SM);
      if (!Def || !Def.getMacroInfo())
        continue;

      // Ensure the macro definition active at Loc still has this spelling.
      const MacroInfo *MI = Def.getMacroInfo();
      if (!MI->isObjectLike() || Tokens.size() != MI->getNumTokens() ||
          !std::equal(Tokens.begin(), Tokens.end(), MI->tokens_begin()))
        continue;

      // Choose the matching macro defined latest before Loc.
      SourceLocation Location = Def.getLocation();
      assert(Location.isInvalid() ||
             SM.isBeforeInTranslationUnit(Location, Loc));
      if (BestLocation.isInvalid() ||
          (Location.isValid() &&
           SM.isBeforeInTranslationUnit(BestLocation, Location))) {
        BestLocation = Location;
        BestSpelling = II->getName();
      }
    }
    return BestSpelling;
  }

  void reportInvalidationSite(const Expr *InvalidationExpr,
                              StringRef InvalidatedSubject) {
    auto Diag = isFreeingExpr(InvalidationExpr)
                    ? diag::note_lifetime_safety_freed_here
                    : diag::note_lifetime_safety_invalidated_here;
    S.Diag(InvalidationExpr->getExprLoc(), Diag)
        << InvalidatedSubject << InvalidationExpr->getSourceRange();
  }

  void reportUseAfterInvalidationImpl(SourceLocation IssueLoc,
                                      SourceRange IssueRange,
                                      StringRef InvalidatedSubject,
                                      const Expr *InvalidationExpr,
                                      llvm::ArrayRef<const Expr *> ExprChain,
                                      const UseSite &Use,
                                      StringRef ShortSubject) {
    auto WarnDiag =
        getInvalidationWarnDiag(isFreeingExpr(InvalidationExpr), Use.getKind());
    // Don't enable this via -Weverything - see rdar://190623069.
    if (!IsDiagEnabledExcludingWeverything(WarnDiag, IssueLoc))
      return;

    if (S.getLangOpts().SafeCXX && Use.getKind() == UseKind::Explicit &&
        !isFreeingExpr(InvalidationExpr)) {
      reportSafeCXXInvalidation(IssueLoc, IssueRange, ShortSubject,
                                InvalidationExpr, ExprChain, Use);
      return;
    }
    S.Diag(IssueLoc, getInvalidationWarnDiag(isFreeingExpr(InvalidationExpr),
                                             Use.getKind()))
        << InvalidatedSubject << IssueRange;
    reportInvalidationSite(InvalidationExpr, InvalidatedSubject);
    reportAliasingChain(ExprChain);
    reportUseNote(Use);
  }

  // A library method (in a system header, not std) with no SafeCXXEffect note: the
  // checker takes the worst case for it, not what it is known to do, so the
  // message says that, naming the method as the notes would ('tp::vec::erase').
  // Empty for anything else.
  std::string unnotedLibraryMethod(const Expr *Call) {
    const auto *CE = dyn_cast_or_null<CallExpr>(Call);
    const auto *MD =
        CE ? dyn_cast_or_null<CXXMethodDecl>(CE->getDirectCallee()) : nullptr;
    if (!MD || MD->hasAttr<SafeCXXEffectAttr>() || !MD->getIdentifier())
      return "";
    SourceManager &SM = S.getSourceManager();
    if (!SM.isInSystemHeader(SM.getExpansionLoc(MD->getLocation())))
      return "";
    const CXXRecordDecl *RD = MD->getParent();
    // The std notes are the compiler's own: a std member left out of them
    // (list::pop_front) is left out on purpose.
    if (lifetimes::isInStlNamespace(RD))
      return "";
    std::string Class = RD->getQualifiedNameAsString();
    if (const auto *Spec = dyn_cast<ClassTemplateSpecializationDecl>(RD))
      Class = Spec->getSpecializedTemplate()->getQualifiedNameAsString();
    return Class + "::" + MD->getNameAsString();
  }

  // Safe C++ users meet this error first and most: say what dangles (the
  // reference, not the container), what the call may do, and the fix, in
  // plain words instead of "is later invalidated".
  void reportSafeCXXInvalidation(SourceLocation IssueLoc, SourceRange IssueRange,
                                 StringRef Container,
                                 const Expr *InvalidationExpr,
                                 llvm::ArrayRef<const Expr *> ExprChain,
                                 const UseSite &Use) {
    DiagnosticIDs &IDs = *S.getDiagnostics().getDiagnosticIDs();
    auto Custom = [&](DiagnosticIDs::Class C, StringRef Text) {
      return IDs.getCustomDiagID(DiagnosticIDs::CustomDiagDesc(
          C == DiagnosticIDs::CLASS_NOTE ? diag::Severity::Fatal
                                         : diag::Severity::Error,
          Text.str(), C));
    };
    // The borrow by name: 'r', 'it', 'sv'. A view passed by value is used
    // through its copy, so look through the copy to the variable. Range-for's
    // iterators are compiler-made (__begin1, __end1): name the loop instead.
    std::string Borrow = "this";
    std::string Fix = "keep an index instead of a reference, iterator or "
                      "view, or take it again after the call";
    const Expr *E = Use.getExpr();
    while (E) {
      E = E->IgnoreParenImpCasts();
      if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
          CE && CE->getNumArgs() == 1) {
        E = CE->getArg(0);
        continue;
      }
      if (const auto *MTE = dyn_cast<MaterializeTemporaryExpr>(E)) {
        E = MTE->getSubExpr();
        continue;
      }
      break;
    }
    if (const auto *DRE = dyn_cast_or_null<DeclRefExpr>(E)) {
      const ValueDecl *D = DRE->getDecl();
      if (D->isImplicit() && D->getName().starts_with("__")) {
        Borrow = "the range-for loop's iterator";
        Fix = "loop over indexes instead, or collect the changes and make "
              "them after the loop";
      } else {
        Borrow = "'" + D->getNameAsString() + "'";
      }
    } else if (E && !isa<CXXThisExpr>(E)) {
      // An unnamed borrow, such as the result of g[0] passed straight to a
      // call: quote the expression rather than calling it "this".
      CharSourceRange R = CharSourceRange::getTokenRange(E->getSourceRange());
      StringRef Text = Lexer::getSourceText(R, S.getSourceManager(),
                                            S.getLangOpts());
      // Only quote text that reads as an expression: not range-for's ':',
      // not the container's own name, not a comma list.
      std::string Quoted = "'" + Text.str() + "'";
      if (!Text.empty() && Text.size() <= 40 &&
          Text.find_first_of("\n,") == StringRef::npos &&
          (isAsciiIdentifierStart(Text[0]) || Text[0] == '*') &&
          Quoted != Container)
        Borrow = "the result of " + Quoted;
    }
    // A parameter used after a call that may free part of it (what it
    // borrows is the caller's and never ends here: Checker.cpp,
    // crossesParamTargets), so "'p' points into 'p'" would read oddly.
    if (Borrow == Container)
      S.Diag(IssueLoc, Custom(DiagnosticIDs::CLASS_ERROR,
                              "a later call may move or free part of %0 "
                              "before %0 is used again [%1]"))
          << Borrow << safeCXXCode(SafeCXXRule::CallChangesBorrowed)
          << IssueRange;
    else
      S.Diag(IssueLoc, Custom(DiagnosticIDs::CLASS_ERROR,
                              "%0 points into %1, which a later call may move "
                              "or free before %0 is used [%2]"))
          << Borrow << Container
          << safeCXXCode(SafeCXXRule::CallChangesBorrowed) << IssueRange;
    // An implicit destructor call has no expression of its own: the analysis
    // hands over the destroyed variable (a DeclRefExpr at its scope's end)
    // or the temporary, which no call ever is.
    if (const auto *DRE = dyn_cast<DeclRefExpr>(InvalidationExpr))
      S.Diag(DRE->getLocation(),
             Custom(DiagnosticIDs::CLASS_NOTE,
                    "%0 is destroyed here, and its destructor may change "
                    "what %1 holds"))
          << DRE->getDecl() << Container;
    else if (isa<CXXBindTemporaryExpr, MaterializeTemporaryExpr>(
                 InvalidationExpr))
      S.Diag(InvalidationExpr->getExprLoc(),
             Custom(DiagnosticIDs::CLASS_NOTE,
                    "this temporary's destructor may change what %0 holds "
                    "when it runs"))
          << Container << InvalidationExpr->getSourceRange();
    else if (std::string Name = unnotedLibraryMethod(InvalidationExpr);
             !Name.empty())
      S.Diag(InvalidationExpr->getExprLoc(),
             Custom(DiagnosticIDs::CLASS_NOTE,
                    "no notes for '%0', so the checker assumes it may move "
                    "or free what %1 holds; describe it in API notes"))
          << Name << Container << InvalidationExpr->getSourceRange();
    else
      S.Diag(InvalidationExpr->getExprLoc(),
             Custom(DiagnosticIDs::CLASS_NOTE,
                    "this call may move or free what %0 holds"))
          << Container << InvalidationExpr->getSourceRange();
    reportAliasingChain(ExprChain);
    S.Diag(Use.getLoc(),
           Custom(DiagnosticIDs::CLASS_NOTE,
                  "%0 is used here; %1"))
        << Borrow << Fix << Use.getRange();
  }

  static unsigned getInvalidationWarnDiag(bool IsFree, UseKind Kind) {
    if (Kind == UseKind::Destructor)
      return IsFree
                 ? diag::warn_lifetime_safety_destructor_use_after_scope
                 : diag::warn_lifetime_safety_destructor_use_after_invalidation;
    return IsFree ? diag::warn_lifetime_safety_use_after_free
                  : diag::warn_lifetime_safety_invalidation;
  }

  void reportUseNote(const UseSite &Use) {
    switch (Use.getKind()) {
    case UseKind::Explicit:
      S.Diag(Use.getLoc(), diag::note_lifetime_safety_used_here)
          << Use.getRange();
      return;
    case UseKind::Destructor:
      S.Diag(Use.getLoc(), diag::note_lifetime_safety_used_by_destructor)
          << Use.getScopeExitVD();
      return;
    case UseKind::Cleanup:
      S.Diag(Use.getLoc(), diag::note_lifetime_safety_used_by_cleanup)
          << Use.getScopeExitVD();
      return;
    }
    llvm_unreachable("unknown UseKind");
  }

  std::string getLifetimeBoundFixItText(SourceLocation Loc, bool LeadingSpace,
                                        bool AllowGNUAttrMacro = true) {
    const bool UseCXX11AttrSpelling =
        S.getLangOpts().CPlusPlus || S.getLangOpts().C23;
    const StringRef Fallback = UseCXX11AttrSpelling
                                   ? "[[clang::lifetimebound]]"
                                   : "__attribute__((lifetimebound))";
    StringRef Spelling = S.getLangOpts().LifetimeSafetyLifetimeBoundMacro;
    if (Spelling.empty() && Loc.isValid()) {
      const Preprocessor &PP = S.getPreprocessor();
      if (UseCXX11AttrSpelling)
        Spelling = getLastCachedMacroWithSpelling(
            Loc,
            {tok::l_square, tok::l_square, PP.getIdentifierInfo("clang"),
             tok::coloncolon, PP.getIdentifierInfo("lifetimebound"),
             tok::r_square, tok::r_square},
            ClangLifetimeBoundMacroCache);

      if (Spelling.empty() && AllowGNUAttrMacro)
        Spelling = getLastCachedMacroWithSpelling(
            Loc,
            {tok::kw___attribute, tok::l_paren, tok::l_paren,
             PP.getIdentifierInfo("lifetimebound"), tok::r_paren, tok::r_paren},
            GNULifetimeBoundMacroCache);
    }
    const std::string Text = Spelling.empty() ? Fallback.str() : Spelling.str();
    return LeadingSpace ? " " + Text : Text + " ";
  }

  std::pair<SourceLocation, std::string>
  getLifetimeBoundFixIt(const ParmVarDecl *Decl) {
    SourceLocation InsertionPoint = Lexer::getLocForEndOfToken(
        Decl->getEndLoc(), 0, S.getSourceManager(), S.getLangOpts());
    bool LeadingSpace = true;

    if (!Decl->getIdentifier()) {
      // For unnamed parameters, placing attributes after the type would be
      // parsed as a type attribute, not a parameter attribute.
      InsertionPoint = Decl->getBeginLoc();
      LeadingSpace = false;
    } else if (Decl->hasDefaultArg()) {
      // If the parameter has a default argument, place the attribute after the
      // named argument.
      InsertionPoint = Lexer::getLocForEndOfToken(
          Decl->getLocation(), 0, S.getSourceManager(), S.getLangOpts());
    }
    return {InsertionPoint,
            getLifetimeBoundFixItText(InsertionPoint, LeadingSpace)};
  }

  std::pair<SourceLocation, std::string>
  getLifetimeBoundFixIt(const CXXMethodDecl *MD) {
    const auto MDL = MD->getTypeSourceInfo()->getTypeLoc();
    SourceLocation InsertionPoint = Lexer::getLocForEndOfToken(
        MDL.getEndLoc(), 0, S.getSourceManager(), S.getLangOpts());

    if (const auto *FPT = MD->getType()->getAs<FunctionProtoType>();
        FPT && FPT->hasTrailingReturn()) {
      // For trailing return types, 'getEndLoc()' includes the return type
      // after '->', placing the attribute in an invalid position.
      // Instead use 'getLocalRangeEnd()' which gives the '->' location
      // for trailing returns, so find the last token before it.
      const auto FTL = MDL.getAs<FunctionTypeLoc>();
      assert(FTL);
      InsertionPoint = Lexer::getLocForEndOfToken(
          Lexer::findPreviousToken(FTL.getLocalRangeEnd(), S.getSourceManager(),
                                   S.getLangOpts(),
                                   /*IncludeComments=*/false)
              ->getLocation(),
          0, S.getSourceManager(), S.getLangOpts());
    }
    return {InsertionPoint,
            getLifetimeBoundFixItText(InsertionPoint, /*LeadingSpace=*/true,
                                      /*AllowGNUAttrMacro=*/false)};
  }

  /// Reports are emitted unconditionally by the analysis, so make sure none of
  /// them leaks out because of -Weverything alone - see rdar://190623069.
  bool IsDiagEnabledExcludingWeverything(unsigned DiagID,
                                         SourceLocation Loc) const {
    const DiagnosticsEngine &Diags = S.getDiagnostics();
    return clang::IsDiagEnabledExcludingWeverything(Diags, DiagID, Loc);
  }

  std::string getDiagSubjectDescription(const ValueDecl *VD) {
    std::string Res;
    llvm::raw_string_ostream OS(Res);
    if (isa<FieldDecl>(VD)) {
      OS << "field";
    } else if (isa<ParmVarDecl>(VD)) {
      OS << "parameter";
    } else if (const auto *Var = dyn_cast<VarDecl>(VD)) {
      if (Var->isStaticLocal() || Var->isStaticDataMember())
        OS << "static variable";
      else if (Var->hasGlobalStorage())
        OS << "global variable";
      else
        OS << "local variable";
    } else {
      OS << "variable";
    }
    OS << " '";
    VD->getNameForDiagnostic(OS, S.getPrintingPolicy(), /*Qualified=*/false);
    OS << "'";
    return Res;
  }

  // The container by name alone ('v', 'obj.items'), for Safe C++'s shorter
  // wording; anything else falls back to the full description.
  std::string getShortSubject(const Expr *E) {
    const Expr *Inner = ignoreParensAndImpCasts(E);
    if (const auto *DRE = dyn_cast<DeclRefExpr>(Inner))
      return "'" + DRE->getDecl()->getNameAsString() + "'";
    if (const auto *ME = dyn_cast<MemberExpr>(Inner))
      return "'" + ME->getMemberDecl()->getNameAsString() + "'";
    return getDiagSubjectDescription(E);
  }

  std::string getDiagSubjectDescription(const Expr *E) {
    E = ignoreParensAndImpCasts(E);
    if (const auto *DAE = dyn_cast<CXXDefaultArgExpr>(E))
      return getDiagSubjectDescription(DAE->getExpr()->IgnoreParenBaseCasts());
    if (isa<MaterializeTemporaryExpr>(E))
      return "temporary object";
    if (isa<CXXNewExpr>(E))
      return "allocated object";
    // Safe C++ issues a loan on a callee's by-value parameter (a library
    // algorithm's copy of a callable, an __unsafe class member's by-value
    // argument) at the argument that initializes it.
    if (const auto *FC = dyn_cast<CXXFunctionalCastExpr>(E))
      E = FC->getSubExpr()->IgnoreParenImpCasts();
    if (const auto *BTE = dyn_cast<CXXBindTemporaryExpr>(E))
      E = BTE->getSubExpr()->IgnoreParenImpCasts();
    if (isa<LambdaExpr, CXXConstructExpr, InitListExpr>(E))
      if (const auto *RD = E->getType()->getAsCXXRecordDecl()) {
        bool Callable =
            RD->isLambda() ||
            !RD->lookup(RD->getASTContext().DeclarationNames.getCXXOperatorName(
                            OO_Call))
                 .empty();
        return Callable ? "the call's copy of the callable"
                        : "the call's copy of the argument";
      }
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E))
      return getDiagSubjectDescription(DRE->getDecl());
    if (const auto *ME = dyn_cast<MemberExpr>(E))
      if (const auto *VD = dyn_cast<VarDecl>(ME->getMemberDecl()))
        return getDiagSubjectDescription(VD);

    if (const auto *CE = dyn_cast<CallExpr>(E)) {
      const auto *FD = CE->getDirectCallee();
      if (!FD)
        return "result of call";
      std::string Name;
      llvm::raw_string_ostream OS(Name);
      FD->getNameForDiagnostic(OS, S.getPrintingPolicy(),
                               /*Qualified=*/false);
      if (isAllocatingFunction(*FD))
        return "object allocated by '" + Name + "'";
      return "result of call to '" + Name + "'";
    }

    // TODO: Handle other expression types.
    return "expression";
  }

  bool shouldShowInAliasChain(const Expr *CurrExpr, const Expr *LastExpr) {
    CurrExpr = ignoreParensAndImpCasts(CurrExpr);
    LastExpr = ignoreParensAndImpCasts(LastExpr);

    if (!isa<CallExpr, DeclRefExpr>(CurrExpr))
      return false;
    // Source ranges can be used to filter out many implicit expressions,
    // because operations between class objects often involve numerous implicit
    // conversions, yet they share the same source range.
    return CurrExpr->getSourceRange() != LastExpr->getSourceRange();
  }

  void reportAliasingChain(llvm::ArrayRef<const Expr *> OriginExprChain) {
    if (OriginExprChain.empty())
      return;

    const Expr *LastExpr = OriginExprChain.back();
    const Expr *VisibleLastExpr = LastExpr;
    std::string IssueStr = getDiagSubjectDescription(VisibleLastExpr);

    for (const Expr *CurrExpr : reverse(OriginExprChain.drop_back())) {
      if (!shouldShowInAliasChain(CurrExpr, VisibleLastExpr)) {
        LastExpr = CurrExpr;
        continue;
      }
      std::optional<LifetimeBoundParamInfo> ParamInfo =
          getTrackingInfoForCallArg(CurrExpr, LastExpr);
      LastExpr = CurrExpr;
      if (ParamInfo) {
        bool IsImplicitObject = isa<const CXXMethodDecl *>(*ParamInfo);
        bool IsInferred = true;
        std::string ParamName;
        if (!IsImplicitObject) {
          const auto *Param = cast<const ParmVarDecl *>(*ParamInfo);
          if (const auto *Attr = Param->getAttr<LifetimeBoundAttr>())
            IsInferred = Attr->isImplicit();
          ParamName = Param->getIdentifier()
                          ? "'" + Param->getNameAsString() + "'"
                          : "'<unnamed>'";
        } else if (const auto *Attr = getImplicitObjectParamLifetimeBoundAttr(
                       cast<const CXXMethodDecl *>(*ParamInfo))) {
          IsInferred = Attr->isImplicit();
        }
        S.Diag(CurrExpr->getBeginLoc(),
               diag::note_lifetime_safety_aliases_storage_lifetimebound)
            << CurrExpr->getSourceRange() << getDiagSubjectDescription(CurrExpr)
            << IssueStr << IsImplicitObject << ParamName << IsInferred;
      } else
        S.Diag(CurrExpr->getBeginLoc(),
               diag::note_lifetime_safety_aliases_storage)
            << CurrExpr->getSourceRange() << getDiagSubjectDescription(CurrExpr)
            << IssueStr;
      VisibleLastExpr = CurrExpr;
    }
  }

  LifetimeBoundMacroCache ClangLifetimeBoundMacroCache;
  LifetimeBoundMacroCache GNULifetimeBoundMacroCache;
  Sema &S;
};

} // namespace clang::lifetimes

#endif // LLVM_CLANG_LIB_SEMA_SEMALIFETIMESAFETY_H
