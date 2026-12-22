//===- FactsGenerator.cpp - Lifetime Facts Generation -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include <cassert>
#include <string>

#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/OperationKinds.h"
#include "clang/AST/ParentMap.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Facts.h"
#include "clang/Analysis/Analyses/LifetimeSafety/FactsGenerator.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeAnnotations.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Origins.h"
#include "clang/Analysis/Analyses/PostOrderCFGView.h"
#include "clang/Analysis/CFG.h"
#include "clang/Basic/OperatorKinds.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Signals.h"
#include "llvm/Support/TimeProfiler.h"

namespace clang::lifetimes::internal {
using llvm::isa_and_present;

OriginList *FactsGenerator::getOriginsList(const ValueDecl &D) {
  return FactMgr.getOriginMgr().getOrCreateList(&D);
}
OriginList *FactsGenerator::getOriginsList(const Expr &E) {
  return FactMgr.getOriginMgr().getOrCreateList(&E);
}

bool FactsGenerator::hasOrigins(QualType QT) const {
  return FactMgr.getOriginMgr().hasOrigins(QT);
}

bool FactsGenerator::hasOrigins(const Expr *E) const {
  return FactMgr.getOriginMgr().hasOrigins(E);
}

/// Propagates origin information from Src to Dst through all levels of
/// indirection, creating OriginFlowFacts at each level.
///
/// This function enforces a critical type-safety invariant: both lists must
/// have the same shape (same depth/structure). This invariant ensures that
/// origins flow only between compatible types during expression evaluation.
///
/// Examples:
///   - `int* p = &x;` flows origins from `&x` (depth 1) to `p` (depth 1)
///   - `int** pp = &p;` flows origins from `&p` (depth 2) to `pp` (depth 2)
///     * Level 1: pp <- p's address
///     * Level 2: (*pp) <- what p points to (i.e., &x)
///   - `View v = obj;` flows origins from `obj` (depth 1) to `v` (depth 1)
///
/// \param Dst The destination origin list.
/// \param Src The source origin list.
/// \param Kill If true, the destination's existing loans are killed before
///             flowing.
/// \param Block Optional. If provided, the generated flow facts are appended to
///              this specific CFG block. Otherwise, they are appended to the
///              current block being visited.
void FactsGenerator::flow(OriginList *Dst, OriginList *Src, bool Kill,
                          const CFGBlock *Block) {
  if (!Dst)
    return;
  assert(Src &&
         "Dst is non-null but Src is null. List must have the same length");
  assert(Dst->getLength() == Src->getLength() &&
         "Lists must have the same length");

  auto Emit = [&](Fact *F) {
    if (Block)
      FactMgr.appendBlockFact(Block, F);
    else
      CurrentBlockFacts.push_back(F);
  };
  const OriginManager &OM = FactMgr.getOriginMgr();
  // Levels left that must add to, not replace, what a spread put there.
  unsigned NoKill = 0;
  while (Dst && Src) {
    OriginID D = Dst->getOuterOriginID(), S = Src->getOuterOriginID();
    bool K = Kill && NoKill == 0;
    if (NoKill)
      --NoKill;
    Fact *F = FactMgr.createFact<OriginFlowFact>(D, S, K);
    Emit(F);
    if (OM.getParamIndexOf(D))
      ParamExempt.insert(F);
    // Safe C++: a value with several lifetime parameters flows parameter by
    // parameter from one of its own class (the levels that follow pair up).
    // From anything else (lists of equal length but another shape) each
    // parameter gets everything, and the levels that follow only add.
    if (unsigned N = OM.getNumParamOrigins(D)) {
      ParamExempt.insert(F);
      if (OM.getNumParamOrigins(S) != N) {
        for (unsigned I = 0; I < N; ++I) {
          Fact *P = FactMgr.createFact<OriginFlowFact>(
              OM.getParamOrigin(D, I), S, K);
          ParamExempt.insert(P);
          Emit(P);
        }
        NoKill = N;
      }
    }
    Dst = Dst->peelOuterOrigin();
    Src = Src->peelOuterOrigin();
  }
}

OriginID FactsGenerator::paramOrigin(OriginID All, unsigned I) const {
  const OriginManager &OM = FactMgr.getOriginMgr();
  return OM.getNumParamOrigins(All) ? OM.getParamOrigin(All, I) : All;
}

void FactsGenerator::spreadToParamOrigins(llvm::SmallVectorImpl<Fact *> &Facts) {
  const OriginManager &OM = FactMgr.getOriginMgr();
  llvm::SmallVector<Fact *> Out;
  for (Fact *F : Facts) {
    Out.push_back(F);
    if (ParamExempt.contains(F))
      continue;
    if (const auto *IF = F->getAs<IssueFact>()) {
      OriginID O = IF->getOriginID();
      for (unsigned I = 0, N = OM.getNumParamOrigins(O); I < N; ++I)
        Out.push_back(FactMgr.createFact<IssueFact>(IF->getLoanID(),
                                                    OM.getParamOrigin(O, I)));
    } else if (const auto *OF = F->getAs<OriginFlowFact>()) {
      OriginID O = OF->getDestOriginID();
      // A flow that pairs up levels without knowing the shapes match (the
      // result of a call shaped like an argument) may not replace what the
      // flow into the value gave this parameter.
      if (OM.getParamIndexOf(O) && OF->getKillDest()) {
        Out.back() = FactMgr.createFact<OriginFlowFact>(
            O, OF->getSrcOriginID(), /*KillDest=*/false, OF->isInterior(),
            OF->getField(), OF->isAnyDepth());
        continue;
      }
      for (unsigned I = 0, N = OM.getNumParamOrigins(O); I < N; ++I)
        Out.push_back(FactMgr.createFact<OriginFlowFact>(
            OM.getParamOrigin(O, I), OF->getSrcOriginID(), OF->getKillDest(),
            OF->isInterior(), OF->getField(), OF->isAnyDepth()));
    } else if (const auto *KF = F->getAs<KillOriginFact>()) {
      OriginID O = KF->getKilledOrigin();
      for (unsigned I = 0, N = OM.getNumParamOrigins(O); I < N; ++I)
        Out.push_back(
            FactMgr.createFact<KillOriginFact>(OM.getParamOrigin(O, I)));
    } else if (const auto *EF = F->getAs<ExpireFact>()) {
      // A variable's own origins end with it.
      if (std::optional<OriginID> O = EF->getOriginID())
        for (unsigned I = 0, N = OM.getNumParamOrigins(*O); I < N; ++I)
          Out.push_back(
              FactMgr.createFact<KillOriginFact>(OM.getParamOrigin(*O, I)));
    }
  }
  Facts.assign(Out.begin(), Out.end());
}

/// Creates a loan for the storage path of a given declaration.
/// This function should be called whenever an expression naming \p VD
/// represents a borrow.
/// \param VD The declaration whose storage is borrowed.
/// \param IssueExpr The expression (DeclRefExpr or MemberExpr) that initiates
/// the borrow.
/// \return The new Loan on success, nullptr otherwise.
static const Loan *createLoan(FactManager &FactMgr, const ValueDecl &VD,
                              const Expr *IssueExpr) {
  return FactMgr.getLoanMgr().createLoan(AccessPath(&VD), IssueExpr);
}

/// Creates a loan for the storage location of a temporary object.
/// \param MTE The MaterializeTemporaryExpr that represents the temporary
/// binding.
/// \param IssueExpr The expression the loan is reported at, if not \p MTE.
/// \return The new Loan.
static const Loan *createLoan(FactManager &FactMgr,
                              const MaterializeTemporaryExpr *MTE,
                              const Expr *IssueExpr = nullptr) {
  return FactMgr.getLoanMgr().createLoan(AccessPath(MTE),
                                         IssueExpr ? IssueExpr : MTE);
}

/// Creates a loan for an allocation through 'new'
/// \param NE The CXXNewExpr that represents the allocation
/// \return The new Loan on success, nullptr otherwise
static const Loan *createLoan(FactManager &FactMgr, const CXXNewExpr *NE) {
  AccessPath Path(NE);
  return FactMgr.getLoanMgr().createLoan(Path, NE);
}

/// Creates a loan for a heap allocation made by a call (e.g. a function
/// annotated with `ownership_returns`, like `malloc`).
/// \param CE The CallExpr that represents the allocation
/// \return The new Loan on success, nullptr otherwise
static const Loan *createNewAllocLoan(FactManager &FactMgr,
                                      const CallExpr *CE) {
  AccessPath Path(CE);
  return FactMgr.getLoanMgr().createLoan(Path, CE);
}

void FactsGenerator::run() {
  llvm::TimeTraceScope TimeProfile("FactGenerator");
  const CFG &Cfg = *AC.getCFG();
  llvm::SmallVector<Fact *> PlaceholderLoanFacts = issuePlaceholderLoans();
  if (AC.getASTContext().getLangOpts().SafeCXX && AC.getBody()) {
    struct RangeFors : RecursiveASTVisitor<RangeFors> {
      FactsGenerator &G;
      llvm::SmallPtrSetImpl<const Expr *> &Calls;
      RangeFors(FactsGenerator &G, llvm::SmallPtrSetImpl<const Expr *> &Calls)
          : G(G), Calls(Calls) {}
      bool TraverseLambdaExpr(LambdaExpr *) { return true; }
      static const CXXMemberCallExpr *accessorCall(const DeclStmt *DS) {
        const auto *VD = DS && DS->isSingleDecl()
                             ? dyn_cast<VarDecl>(DS->getSingleDecl())
                             : nullptr;
        const auto *Call =
            VD && VD->getInit()
                ? dyn_cast<CXXMemberCallExpr>(VD->getInit()->IgnoreImplicit())
                : nullptr;
        const CXXMethodDecl *MD = Call ? Call->getMethodDecl() : nullptr;
        return MD && isSafeCXXRangeForAccessor(*MD) ? Call : nullptr;
      }
      bool VisitCXXForRangeStmt(CXXForRangeStmt *S) {
        const auto *B = accessorCall(S->getBeginStmt());
        const auto *E = accessorCall(S->getEndStmt());
        if (B && E) {
          Calls.insert(B);
          Calls.insert(E);
        }
        G.trackLoopElements(*S);
        return true;
      }
    } V(*this, RangeForAccessorCalls);
    V.TraverseStmt(const_cast<Stmt *>(AC.getBody()));
  }
  // Iterate through the CFG blocks in reverse post-order to ensure that
  // initializations and destructions are processed in the correct sequence.
  for (const CFGBlock *Block : *AC.getAnalysis<PostOrderCFGView>()) {
    CurrentBlockFacts.clear();
    EscapesInCurrentBlock.clear();
    CurrentBlock = Block;
    // Safe C++: an exception leaves the try block without its scope ends.
    // Entering a handler ends every loan taken inside the try block, whatever
    // it points to (the checker decides which loans those are, from where each
    // was issued), so no list of storage kinds can leave one out.
    // The destructors the unwind runs can still change what a borrow taken
    // before the try points into: those are the try block's named locals and
    // the temporaries its references extend, collected below. They come from
    // the AST, not ExtendedTemporaries: a handler can come before the try body
    // in the block order, so the map may not hold them yet.
    if (AC.getASTContext().getLangOpts().SafeCXX)
      if (const auto *Catch = dyn_cast_or_null<CXXCatchStmt>(Block->getLabel()))
        if (const auto *Try = dyn_cast_or_null<CXXTryStmt>(
                AC.getParentMap().getParent(Catch))) {
          struct Locals : RecursiveASTVisitor<Locals> {
            llvm::SmallVector<const VarDecl *, 8> Vars;
            llvm::SmallVector<const MaterializeTemporaryExpr *, 4> Temps;
            bool TraverseLambdaExpr(LambdaExpr *) { return true; }
            bool VisitVarDecl(VarDecl *VD) {
              if (VD->isLocalVarDecl() || VD->isExceptionVariable())
                Vars.push_back(VD);
              return true;
            }
            bool VisitMaterializeTemporaryExpr(MaterializeTemporaryExpr *MTE) {
              if (MTE->getStorageDuration() == SD_Automatic &&
                  MTE->getExtendingDecl())
                Temps.push_back(MTE);
              return true;
            }
          } L;
          L.TraverseStmt(const_cast<CompoundStmt *>(Try->getTryBlock()));
          for (const VarDecl *VD : L.Vars)
            invalidateAtTrustedDestructor(VD, Catch->getBeginLoc());
          for (const MaterializeTemporaryExpr *MTE : L.Temps)
            if (OriginList *List = getOriginsList(*MTE))
              invalidateAtTrustedDestructor(MTE->getType(),
                                            List->peelOuterOrigin(), MTE);
          CurrentBlockFacts.push_back(
              FactMgr.createFact<ExpireFact>(Try, Catch->getBeginLoc()));
        }
    if (Block == &Cfg.getEntry())
      CurrentBlockFacts.append(PlaceholderLoanFacts.begin(),
                               PlaceholderLoanFacts.end());
    for (unsigned I = 0; I < Block->size(); ++I) {
      const CFGElement &Element = Block->Elements[I];
      if (std::optional<CFGStmt> CS = Element.getAs<CFGStmt>())
        Visit(CS->getStmt());
      else if (std::optional<CFGInitializer> Initializer =
                   Element.getAs<CFGInitializer>())
        handleCXXCtorInitializer(Initializer->getInitializer());
      else if (std::optional<CFGLifetimeEnds> LifetimeEnds =
                   Element.getAs<CFGLifetimeEnds>())
        handleLifetimeEnds(*LifetimeEnds);
      else if (std::optional<CFGFullExprCleanup> FullExprCleanup =
                   Element.getAs<CFGFullExprCleanup>()) {
        // Temporaries are destroyed in reverse order of construction, each
        // one's storage ending after its destructor, so a temporary's
        // destructor that runs later in this block may still use the ones
        // built after it: those expire at their own destructor.
        llvm::SmallPtrSet<const CXXBindTemporaryExpr *, 4> LaterDtors;
        for (unsigned J = I + 1; J < Block->size(); ++J)
          if (std::optional<CFGTemporaryDtor> TD =
                  Block->Elements[J].getAs<CFGTemporaryDtor>())
            LaterDtors.insert(TD->getBindTemporaryExpr());
        handleFullExprCleanup(*FullExprCleanup, LaterDtors);
      } else if (std::optional<CFGTemporaryDtor> TemporaryDtor =
                     Element.getAs<CFGTemporaryDtor>()) {
        handleTemporaryDtor(*TemporaryDtor);
      }
    }
    if (Block == &Cfg.getExit())
      handleExitBlock();

    CurrentBlockFacts.append(EscapesInCurrentBlock.begin(),
                             EscapesInCurrentBlock.end());
    if (FactMgr.getOriginMgr().hasParamOrigins())
      spreadToParamOrigins(CurrentBlockFacts);
    FactMgr.addBlockFacts(Block, CurrentBlockFacts);
  }
  FactMgr.computePersistentOrigins(Cfg);
}

OriginList *FactsGenerator::readValue(const Expr *E) {
  OriginList *List = getOriginsList(*E);
  if (!List)
    return nullptr;
  if (!E->isGLValue())
    return List;
  handleAccess(E);
  return List->peelOuterOrigin();
}

// Safe C++: an exception leaving the function destroys the locals in reverse
// order without the cleanup the normal path does first (w.reset()), so a
// local whose destructor may read its borrows may only ever borrow what is
// declared before it. The checker holds every origin of it to that, at every
// point. Registered at the declaration: a scope left only by a throw has no
// lifetime-end element in the CFG.
void FactsGenerator::registerDropCheck(const VarDecl *VD) {
  if (!AC.getASTContext().getLangOpts().SafeCXX || !VD->isLocalVarDecl() ||
      VD->hasGlobalStorage() ||
      !(VD->hasAttr<CleanupAttr>() || destructorMayUseBorrows(VD->getType())))
    return;
  for (OriginList *L = getOriginsList(*VD); L; L = L->peelOuterOrigin())
    FactMgr.addDropCheckOrigin(VD, L->getOuterOriginID());
}

void FactsGenerator::VisitDeclStmt(const DeclStmt *DS) {
  const CXXForRangeStmt *Loop = LoopElementStmts.lookup(DS);
  if (Loop && DS == Loop->getBeginStmt())
    CurrentBlockFacts.push_back(
        FactMgr.createFact<LoopPassFact>(Loop, std::nullopt));
  for (const Decl *D : DS->decls())
    if (const auto *VD = dyn_cast<VarDecl>(D))
      registerDropCheck(VD);
  for (const Decl *D : DS->decls())
    if (const auto *VD = dyn_cast<VarDecl>(D))
      if (const Expr *InitExpr = VD->getInit()) {
        OriginList *VDList = getOriginsList(*VD);
        if (!VDList)
          continue;
        OriginList *InitList = getOriginsList(*InitExpr);
        assert(InitList && "VarDecl had origins but InitExpr did not");
        flow(VDList, InitList, /*Kill=*/true);
      }
  if (Loop && DS == Loop->getLoopVarStmt())
    if (OriginList *X = getOriginsList(*Loop->getLoopVariable()))
      CurrentBlockFacts.push_back(
          FactMgr.createFact<LoopPassFact>(Loop, X->getOuterOriginID()));
}

// Range-for elements (Safe C++). `for (auto &x : c)` binds x to a different
// element of c on each pass, so a view of x (or of a part of x) taken in one
// pass does not overlap one taken in another: views of the groups can be
// gathered in a loop, as Rust allows with iter_mut.
// Invariant: a loan whose path has the step [L] (PathElement::LoopElement)
// names the element loop L visits in its current pass; [L'] names an element
// it visited in an earlier pass of the same run. [L] and [L'] of one loop are
// apart (safeCXXMayOverlap, PathElement::isApartFrom); every other test reads
// both as '*', and two [L'] may be the same element.
// Established (LoopPassFact, in LoanPropagation): at the begin statement,
// which runs once each time the loop starts over, every [L] and [L'] becomes
// '*' (a later run revisits the elements); right after x is bound, every [L]
// becomes [L'] and x's loans become [L] (c.* becomes c.[L]; a span's target
// $s becomes $s.[L], an element inside it).
// Views are taken through x after that, so only views of x or of a part of x
// get [L]; a view of c, of c[i], or of anything kept from an earlier pass
// keeps '*' or [L'].
// Only when the elements are distinct places each pass (else the loop is
// left as it was, and its views overlap as before):
// - x is a reference bound to *__begin itself, not to a converted temporary;
// - c is a local variable, a parameter or a field of *this (through member
//   accesses), of a std::vector, std::array, std::deque or std::span whose
//   elements own their memory (no pointer, reference, view or shared owner
//   anywhere inside, so two elements cannot reach the same memory);
// - the body never names c's variable (nor `this`, for a field), so the body
//   does not change c or its elements except through x. A change made
//   through another name still invalidates the [L] and [L'] loans as it
//   would '*' ones, since both are '*' to the invalidation test.
// A class met again (Node holding a vector<Node>) adds nothing new.
static bool elementOwnsItsMemory(QualType T,
                                 llvm::SmallPtrSetImpl<const Type *> &Seen) {
  T = T.getCanonicalType().getUnqualifiedType();
  if (!Seen.insert(T.getTypePtr()).second)
    return true;
  if (T->isDependentType() || T->isIncompleteType() || T->isReferenceType() ||
      T->isAnyPointerType() || T->isBlockPointerType() ||
      T->isMemberPointerType() || T->isVariableArrayType())
    return false;
  if (const auto *AT = dyn_cast<ConstantArrayType>(T))
    return elementOwnsItsMemory(AT->getElementType(), Seen);
  if (T->isScalarType())
    return true;
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition() || RD->isLambda() || RD->isUnion() ||
      isGslPointerType(T) || !getSafeCXXViewSource(T).isNull() ||
      isSafeCXXTrustedClass(RD) || isStdCallableWrapperType(RD))
    return false;
  if (isInStlNamespace(RD)) {
    const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
    if (!CTSD || !RD->getIdentifier())
      return false;
    StringRef N = RD->getName();
    // The library's single owners and containers: one object owns what it
    // reaches. Not shared_ptr or weak_ptr, whose objects have several owners.
    if (N == "allocator" || N == "char_traits" || N == "default_delete")
      return true;
    if (N != "vector" && N != "array" && N != "deque" && N != "optional" &&
        N != "unique_ptr" && N != "basic_string" && N != "pair" && N != "tuple")
      return false;
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Pack) {
        for (const TemplateArgument &P : A.pack_elements())
          if (P.getKind() == TemplateArgument::Type &&
              !elementOwnsItsMemory(P.getAsType(), Seen))
            return false;
      } else if (A.getKind() == TemplateArgument::Type &&
                 !elementOwnsItsMemory(A.getAsType(), Seen)) {
        return false;
      }
    }
    return true;
  }
  for (const CXXBaseSpecifier &B : RD->bases())
    if (!elementOwnsItsMemory(B.getType(), Seen))
      return false;
  for (const FieldDecl *FD : RD->fields())
    if (!elementOwnsItsMemory(FD->getType(), Seen))
      return false;
  return true;
}

void FactsGenerator::trackLoopElements(const CXXForRangeStmt &S) {
  const VarDecl *X = S.getLoopVariable();
  const auto *BeginDS = dyn_cast_or_null<DeclStmt>(S.getBeginStmt());
  const VarDecl *Begin = BeginDS && BeginDS->isSingleDecl()
                             ? dyn_cast<VarDecl>(BeginDS->getSingleDecl())
                             : nullptr;
  if (!X || !Begin || !S.getLoopVarStmt() || !S.getRangeInit() ||
      !X->getType()->isReferenceType() || !X->getInit())
    return;
  // x = *__begin, with no temporary between them.
  const Expr *Init = X->getInit()->IgnoreParenImpCasts();
  const Expr *Iter = nullptr;
  if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(Init);
      OC && OC->getOperator() == OO_Star && OC->getNumArgs() == 1)
    Iter = OC->getArg(0);
  else if (const auto *UO = dyn_cast<UnaryOperator>(Init);
           UO && UO->getOpcode() == UO_Deref)
    Iter = UO->getSubExpr();
  const auto *IterRef =
      Iter ? dyn_cast<DeclRefExpr>(Iter->IgnoreParenImpCasts()) : nullptr;
  if (!IterRef || IterRef->getDecl() != Begin || !Init->isGLValue())
    return;
  // c's type: a std container or span of elements that own their memory.
  QualType C = S.getRangeInit()->getType().getNonReferenceType();
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      C.getCanonicalType()->getAsCXXRecordDecl());
  if (!CTSD || !CTSD->getIdentifier() || !isInStlNamespace(CTSD) ||
      CTSD->getTemplateArgs().size() == 0 ||
      CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
    return;
  StringRef N = CTSD->getName();
  if (N != "vector" && N != "array" && N != "deque" && N != "span")
    return;
  llvm::SmallPtrSet<const Type *, 8> Seen;
  if (!elementOwnsItsMemory(CTSD->getTemplateArgs()[0].getAsType(), Seen))
    return;
  // c's place: a local or parameter, or a field of *this, by member access.
  const Expr *Root = S.getRangeInit()->IgnoreParenImpCasts();
  while (const auto *ME = dyn_cast<MemberExpr>(Root)) {
    if (!isa<FieldDecl>(ME->getMemberDecl()))
      return;
    Root = ME->getBase()->IgnoreParenImpCasts();
    if (ME->isArrow() && !isa<CXXThisExpr>(Root))
      return;
  }
  const VarDecl *RootVar = nullptr;
  if (const auto *DRE = dyn_cast<DeclRefExpr>(Root)) {
    RootVar = dyn_cast<VarDecl>(DRE->getDecl());
    if (!RootVar || !RootVar->hasLocalStorage())
      return;
  } else if (!isa<CXXThisExpr>(Root)) {
    return;
  }
  // The body does not name c's variable (or this): it changes c only
  // through x.
  struct Names : RecursiveASTVisitor<Names> {
    const VarDecl *Var;
    bool Found = false;
    bool VisitDeclRefExpr(DeclRefExpr *E) {
      Found |= Var && E->getDecl() == Var;
      return !Found;
    }
    bool VisitCXXThisExpr(CXXThisExpr *) {
      Found |= !Var;
      return !Found;
    }
  } V;
  V.Var = RootVar;
  V.TraverseStmt(const_cast<Stmt *>(S.getBody()));
  if (V.Found)
    return;
  LoopElementStmts[BeginDS] = &S;
  LoopElementStmts[S.getLoopVarStmt()] = &S;
}

// X for X.begin(), X.end(), std::begin(X) (and c-, r-, cr- forms).
static const Expr *rangeBaseExpr(const Expr *E) {
  E = E->IgnoreImplicit();
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
      CE && CE->getNumArgs() == 1)
    E = CE->getArg(0)->IgnoreImplicit();
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E))
    return MC->getImplicitObjectArgument();
  if (const auto *C = dyn_cast<CallExpr>(E); C && C->getNumArgs() == 1)
    return C->getArg(0);
  return nullptr;
}

// The variable X when E is X.begin(), X.end() (or c-, r- forms) or
// std::begin(X) / std::end(X), possibly copied.
static const VarDecl *rangeBaseVar(const Expr *E) {
  const Expr *Base = rangeBaseExpr(E);
  if (!Base)
    return nullptr;
  // up->begin(), (*up).begin(): the object behind a smart pointer variable.
  if (auto OC = getSafeCXXCall(Base->IgnoreParenImpCasts());
      OC && OC->getNumArgs() == 1 &&
      (OC->getOperator() == OO_Arrow || OC->getOperator() == OO_Star))
    Base = OC->getArg(0);
  if (const auto *DRE = dyn_cast<DeclRefExpr>(Base->IgnoreParenImpCasts()))
    return dyn_cast<VarDecl>(DRE->getDecl());
  return nullptr;
}

// Safe C++: whether destroying, copying, moving or assigning a value of T
// may run an __unsafe class's own destructor, copy, move or assignment,
// which may change what the object borrows (a flusher, a logging copy). It
// may: through a field, a base, an array element, or a std class's type
// arguments (a vector, optional or unique_ptr of one). A raw pointer or
// reference to one runs nothing.
static bool
mayRunTrustedSpecialMembers(QualType T,
                            llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen,
                            bool DtorOnly = false) {
  T = T.getNonReferenceType();
  while (const ArrayType *AT = T->getAsArrayTypeUnsafe())
    T = AT->getElementType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !(RD = RD->getDefinition()) || !Seen.insert(RD).second)
    return false;
  if (isSafeCXXTrustedClass(RD)) {
    // A virtual destructor, even a defaulted one, may be a derived class's
    // written destructor: unique_ptr<Base> runs whatever the object is.
    if (const CXXDestructorDecl *D = RD->getDestructor();
        D && (D->isUserProvided() || D->isVirtual()))
      return true;
    for (const CXXConstructorDecl *C : RD->ctors())
      if (!DtorOnly && C->isCopyOrMoveConstructor() && C->isUserProvided())
        return true;
    for (const CXXMethodDecl *M : RD->methods())
      if (!DtorOnly &&
          (M->isCopyAssignmentOperator() || M->isMoveAssignmentOperator()) &&
          M->isUserProvided())
        return true;
  }
  for (const FieldDecl *F : RD->fields())
    if (mayRunTrustedSpecialMembers(F->getType(), Seen, DtorOnly))
      return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (mayRunTrustedSpecialMembers(B.getType(), Seen, DtorOnly))
      return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CTSD && isInStlNamespace(CTSD))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          mayRunTrustedSpecialMembers(A.getAsType(), Seen, DtorOnly))
        return true;
  return false;
}

static bool mayRunTrustedSpecialMembers(QualType T) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 8> Seen;
  return mayRunTrustedSpecialMembers(T, Seen);
}

// Whether destroying a T runs an __unsafe class's own destructor, directly or
// through a field, base, array element or library holder.
static bool mayRunTrustedDestructor(QualType T) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 8> Seen;
  return mayRunTrustedSpecialMembers(T, Seen, /*DtorOnly=*/true);
}

// Safe C++: an __unsafe class's destructor may change what the object borrows
// (T14), so destroying one, at scope end, at the end of a full-expression or
// on any jump or unwind out of its scope, is a non-const call on it and
// everything it holds (T10), as an explicit reset() or clear() is. At is the
// object (a DeclRefExpr made for a named variable, else the temporary), which
// the error names as the destructor's site.
void FactsGenerator::invalidateAtTrustedDestructor(QualType Ty, OriginList *L,
                                                   const Expr *At) {
  if (!AC.getASTContext().getLangOpts().SafeCXX || !At ||
      !mayRunTrustedDestructor(Ty))
    return;
  for (; L; L = L->peelOuterOrigin())
    CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
        L->getOuterOriginID(), At, /*InteriorOnly=*/true));
}

void FactsGenerator::invalidateAtTrustedDestructor(const VarDecl *VD,
                                                   SourceLocation Loc) {
  if (!AC.getASTContext().getLangOpts().SafeCXX ||
      !mayRunTrustedDestructor(VD->getType()))
    return;
  ASTContext &Ctx = AC.getASTContext();
  auto *DRE = DeclRefExpr::Create(
      Ctx, NestedNameSpecifierLoc(), SourceLocation(),
      const_cast<VarDecl *>(VD), /*RefersToEnclosingVariableOrCapture=*/false,
      Loc, VD->getType().getNonReferenceType(), VK_LValue);
  invalidateAtTrustedDestructor(VD->getType(), getOriginsList(*VD), DRE);
}

// Safe C++: whether a constructor of RD that is not a copy or move one may be
// chosen for a single argument of type Arg. Overload resolution is not
// redone here; instead: when a copy or move constructor binds the argument
// directly (an exact match), only a constructor template (N(T&) beats
// N(const N&) for a non-const lvalue) or an inherited one can win over it,
// since any other constructor needs a conversion. When unsure, it may.
static bool mayBuildFromSameClassWithoutCopy(const CXXRecordDecl *RD,
                                             QualType Arg, bool IsLValue) {
  const CXXRecordDecl *Def = RD->getDefinition();
  if (!Def)
    return true;
  auto Binds = [&](QualType P) {
    const auto *Ref = P->getAs<ReferenceType>();
    if (!Ref)
      return false;
    QualType To = Ref->getPointeeType();
    if (To->getAsCXXRecordDecl() == nullptr ||
        To->getAsCXXRecordDecl()->getCanonicalDecl() !=
            Def->getCanonicalDecl() ||
        !To.isAtLeastAsQualifiedAs(Arg, Def->getASTContext()))
      return false;
    if (isa<RValueReferenceType>(Ref))
      return !IsLValue;
    return IsLValue || (To.isConstQualified() && !To.isVolatileQualified());
  };
  ASTContext &Ctx = Def->getASTContext();
  QualType Self = Ctx.getCanonicalTagType(Def);
  bool CopyBinds = false;
  if (Def->needsImplicitCopyConstructor())
    CopyBinds |= Binds(Def->implicitCopyConstructorHasConstParam()
                           ? Ctx.getLValueReferenceType(Self.withConst())
                           : Ctx.getLValueReferenceType(Self));
  if (Def->needsImplicitMoveConstructor())
    CopyBinds |= Binds(Ctx.getRValueReferenceType(Self));
  for (const Decl *D : Def->decls()) {
    if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D)) {
      const auto *C = dyn_cast<CXXConstructorDecl>(FTD->getTemplatedDecl());
      if (C && C->getMinRequiredArguments() <= 1 &&
          (C->getNumParams() >= 1 || C->isVariadic()))
        return true;
    } else if (isa<UsingDecl, ConstructorUsingShadowDecl>(D)) {
      if (cast<NamedDecl>(D)->getDeclName().getNameKind() ==
          DeclarationName::CXXConstructorName)
        return true;
    } else if (const auto *C = dyn_cast<CXXConstructorDecl>(D)) {
      if (C->isCopyOrMoveConstructor() && C->getNumParams() >= 1)
        CopyBinds |= Binds(C->getParamDecl(0)->getType());
    }
  }
  return !CopyBinds;
}

// Whether parameter P of a library function template forwards its argument
// (Args&&... args, U&& v) to whatever the function builds, rather than taking
// a position or a tag (vector::emplace's iterator, std::in_place).
static bool isForwardingParam(const FunctionDecl &FD, const ParmVarDecl *P) {
  const FunctionTemplateDecl *FTD = FD.getPrimaryTemplate();
  if (!FTD || !P)
    return false;
  const FunctionDecl *Pattern = FTD->getTemplatedDecl();
  unsigned Idx = P->getFunctionScopeIndex(), PIdx = Idx;
  for (unsigned K = 0; K < Pattern->getNumParams(); ++K)
    if (Pattern->getParamDecl(K)->isParameterPack() && Idx >= K) {
      unsigned PackLen = FD.getNumParams() + 1 - Pattern->getNumParams();
      PIdx = Idx < K + PackLen ? K : Idx + 1 - PackLen;
      break;
    }
  if (PIdx >= Pattern->getNumParams())
    return true;
  QualType T = Pattern->getParamDecl(PIdx)->getType();
  if (const auto *PE = T->getAs<PackExpansionType>())
    T = PE->getPattern();
  const auto *TT = T.getNonReferenceType()->getAs<TemplateTypeParmType>();
  return TT && TT->getDepth() == FTD->getTemplateParameters()->getDepth();
}

// Safe C++: whether the library building an element of type E from argument
// I of FD (emplace, make_unique, in_place) may run an __unsafe class's
// constructor written to take the argument by reference, which may keep its
// address (T9). Only a copy or move promises not to (T6 d), so this asks
// which constructor overload resolution must pick, not just the argument's
// type: a single forwarded argument of E's own class that a copy or move
// constructor binds exactly, with no constructor template that could win.
static bool buildsTrustedFromAddress(QualType E, const FunctionDecl &FD,
                                     ArrayRef<const Expr *> Args, unsigned I) {
  const auto *ERD = E->getAsCXXRecordDecl();
  if (!ERD || !isSafeCXXTrustedClass(ERD))
    return false;
  QualType T = Args[I]->getType().getNonReferenceType();
  const auto *ARD = T->getAsCXXRecordDecl();
  if (!ARD || ARD->getCanonicalDecl() != ERD->getCanonicalDecl())
    return true;
  for (unsigned J = 0; J < Args.size(); ++J)
    if (isForwardingParam(FD, getParamForArg(FD, J)) != (J == I))
      return true;
  return mayBuildFromSameClassWithoutCopy(ERD, T, Args[I]->isLValue());
}

// The objects a container expression may denote: both arms of a ?:, the
// right of a comma, under parentheses, casts that keep the same object and
// std::move or std::forward. Borrows added through the expression go to each
// of them; the expression's own origins are a copy nothing reads later.
static void collectDenotedObjects(const Expr *E,
                                  llvm::SmallVectorImpl<const Expr *> &Out) {
  E = E->IgnoreParens();
  if (const auto *CE = dyn_cast<CastExpr>(E);
      CE &&
      (CE->getCastKind() == CK_NoOp || CE->getCastKind() == CK_DerivedToBase ||
       CE->getCastKind() == CK_UncheckedDerivedToBase))
    return collectDenotedObjects(CE->getSubExpr(), Out);
  if (const auto *CO = dyn_cast<ConditionalOperator>(E);
      CO && CO->isGLValue()) {
    collectDenotedObjects(CO->getTrueExpr(), Out);
    return collectDenotedObjects(CO->getFalseExpr(), Out);
  }
  if (const auto *BO = dyn_cast<BinaryOperator>(E);
      BO && BO->getOpcode() == BO_Comma)
    return collectDenotedObjects(BO->getRHS(), Out);
  if (const auto *Call = dyn_cast<CallExpr>(E);
      Call && Call->getNumArgs() == 1 &&
      isStdReferenceCast(Call->getDirectCallee()))
    return collectDenotedObjects(Call->getArg(0), Out);
  Out.push_back(E);
}

// The temporary an expression materializes, under the casts that keep the
// same object (Tag(x) as a functional cast, a no-op const).
static const CXXBindTemporaryExpr *getBoundTemporary(const Expr *E) {
  while (true) {
    if (const auto *ICE = dyn_cast<ImplicitCastExpr>(E))
      E = ICE->getSubExpr();
    else if (const auto *FC = dyn_cast<CXXFunctionalCastExpr>(E))
      E = FC->getSubExpr();
    else if (const auto *PE = dyn_cast<ParenExpr>(E))
      E = PE->getSubExpr();
    else
      return dyn_cast<CXXBindTemporaryExpr>(E);
  }
}

// Whether a callee may write through a view or iterator it is given. Library
// operators and members (it != end, std::next) only read or move them; the
// library's algorithms (free, or the std::ranges objects) and code of our own
// may write.
static bool mayWriteThroughViews(const FunctionDecl *FD) {
  if (!isInStlNamespace(FD))
    return true;
  // A call operator is an algorithm object (std::ranges::sort, or what a
  // library algorithm forwards to); other members and operators only read
  // or move the iterators they are given.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
    return MD->getOverloadedOperator() == OO_Call;
  return !FD->isOverloadedOperator();
}

// A view class with a field that is not a borrow (an int, an array) can hand
// out a borrow of the view object itself; one holding only borrows cannot.
static bool viewHasPlainFields(const CXXRecordDecl *RD) {
  for (const FieldDecl *F : RD->fields()) {
    QualType T = F->getType();
    if (!T->isReferenceType() && !T->isPointerType() && !isPointerLikeType(T))
      return true;
  }
  return false;
}

static bool isSafeCXXElementStep(const FunctionDecl *FD,
                                 bool IsGslConstruction) {
  // A [[gsl::Owner]] class of our own vouches for its element accessors as
  // the library does for its own (isSafeCXXElementAccessor): v[0] is one
  // step in, so a write to a field of the element keeps the reference.
  if (!isInStlNamespace(FD)) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    return MD && isSafeCXXOwnerClass(MD->getParent()) &&
           isSafeCXXElementAccessor(*MD);
  }
  if (IsGslConstruction)
    return true;
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
    return isSafeCXXElementAccessor(*MD);
  return FD->getIdentifier() &&
         llvm::is_contained(
             {"begin", "end", "cbegin", "cend", "rbegin", "rend", "data"},
             FD->getName());
}

// The name of a library algorithm (std::sort, or std::ranges::sort, an
// object), not a container's member.
static StringRef libraryAlgorithmName(const FunctionDecl *FD) {
  if (!isInStlNamespace(FD))
    return {};
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      MD && MD->getOverloadedOperator() != OO_Call)
    return {};
  return getLibraryCallName(FD);
}

// Library calls known to leave the elements of their input ranges as they
// were: [alg.nonmodifying], the sorted-range and heap queries, the folds, and
// the algorithms that read one range and write another only through an output
// iterator or output range (which has a role of its own). Every other library
// algorithm, free or a std::ranges object, is taken to change or move from its
// inputs, so one missing here (std::move(first, last, out), move_backward,
// shift_left, uninitialized_move) ends borrows into its input elements.
static bool algorithmOnlyReadsInputs(StringRef N) {
  static const llvm::StringSet<> Names = {
      // Iterator and range access: they move iterators, not elements.
      "begin", "end", "cbegin", "cend", "rbegin", "rend", "crbegin", "crend",
      "size", "ssize", "empty", "data", "next", "prev", "distance", "advance",
      "as_const",
      // Non-modifying sequence operations.
      "all_of", "any_of", "none_of", "find", "find_if", "find_if_not",
      "find_last", "find_last_if", "find_last_if_not", "find_end",
      "find_first_of", "adjacent_find", "count", "count_if", "mismatch",
      "equal", "is_permutation", "search", "search_n", "starts_with",
      "ends_with", "contains", "contains_subrange",
      // Queries on sorted ranges and heaps, and comparisons.
      "is_sorted", "is_sorted_until", "is_partitioned", "partition_point",
      "lower_bound", "upper_bound", "equal_range", "binary_search", "includes",
      "is_heap", "is_heap_until", "min_element", "max_element",
      "minmax_element", "lexicographical_compare",
      "lexicographical_compare_three_way", "min", "max", "minmax", "clamp",
      // Folds.
      "fold_left", "fold_left_first", "fold_right", "fold_right_last",
      "fold_left_with_iter", "fold_left_first_with_iter", "accumulate",
      "reduce", "transform_reduce", "inner_product",
      // Read the input, write through the output only.
      "copy", "copy_n", "copy_if", "copy_backward", "reverse_copy",
      "rotate_copy", "remove_copy", "remove_copy_if", "replace_copy",
      "replace_copy_if", "unique_copy", "partition_copy", "partial_sort_copy",
      "merge", "set_union", "set_intersection", "set_difference",
      "set_symmetric_difference", "partial_sum", "adjacent_difference",
      "exclusive_scan", "inclusive_scan", "transform_exclusive_scan",
      "transform_inclusive_scan", "sample", "uninitialized_copy",
      "uninitialized_copy_n"};
  return Names.contains(N);
}

// An algorithm also changes its input elements when it hands them to a
// callable (predicate, function, projection) that takes them by non-const
// reference: all_of with such a predicate writes as for_each does.
static bool algorithmWritesInputs(const FunctionDecl *FD,
                                  ArrayRef<const Expr *> Args) {
  StringRef N = libraryAlgorithmName(FD);
  if (N.empty())
    return false;
  // std::move(x) and std::forward<T>(x) only cast; std::move(first, last,
  // out) moves from every element of its input.
  bool Cast = (N == "move" || N == "forward") && FD->getNumParams() == 1;
  if (!Cast && !algorithmOnlyReadsInputs(N))
    return true;
  // The object of std::ranges::all_of(...) is no callable it is given.
  for (unsigned I = 0; I < Args.size(); ++I)
    if (getParamForArg(*FD, I) &&
        callableMayWriteArgs(Args[I]->getType(),
                             safeCXXLibraryElementType(Args)))
      return true;
  return false;
}

// The container or stream a sink argument (std::back_inserter(v),
// std::inserter(v, p), std::ostream_iterator<T>(os)) appends to, or null.
static const Expr *sinkTarget(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  while (true) {
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
      E = M->getSubExpr()->IgnoreParenImpCasts();
    else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
      E = B->getSubExpr()->IgnoreParenImpCasts();
    else if (const auto *C = dyn_cast<CXXFunctionalCastExpr>(E))
      E = C->getSubExpr()->IgnoreParenImpCasts();
    else if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
             CE && CE->getNumArgs() == 1 && CE->getConstructor() &&
             CE->getConstructor()->isCopyOrMoveConstructor())
      E = CE->getArg(0)->IgnoreParenImpCasts();
    else
      break;
  }
  const auto *RD = E->getType()->getAsCXXRecordDecl();
  if (!RD || !RD->getIdentifier() || !isInStlNamespace(RD))
    return nullptr;
  StringRef N = RD->getName();
  if (N != "back_insert_iterator" && N != "front_insert_iterator" &&
      N != "insert_iterator" && N != "ostream_iterator" &&
      N != "ostreambuf_iterator")
    return nullptr;
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E))
    return CE->getNumArgs() ? CE->getArg(0) : nullptr;
  if (const auto *Call = dyn_cast<CallExpr>(E))
    return Call->getNumArgs() ? Call->getArg(0) : nullptr;
  return nullptr;
}

// A position argument: a library method's parameter of the container's own
// iterator type (not a template parameter, which takes an input range).
static bool isSafeCXXPositionArg(const FunctionDecl *FD, unsigned I) {
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  // A library algorithm object (std::ranges::rotate) is not a container.
  if (!MD || !hasImplicitObjectArg(*MD) || !isInStlNamespace(FD) ||
      MD->getOverloadedOperator() == OO_Call)
    return false;
  const ParmVarDecl *P = getParamForArg(*FD, I);
  if (!P || !isLibraryIteratorType(P->getType()) ||
      P->getType()->isReferenceType())
    return false;
  const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
  const ParmVarDecl *PP =
      Pattern && P->getFunctionScopeIndex() < Pattern->getNumParams()
          ? Pattern->getParamDecl(P->getFunctionScopeIndex())
          : nullptr;
  return !(PP && PP->getType()->getAs<TemplateTypeParmType>());
}

// A smart pointer's assignment or reset: the standard says the new pointer
// is taken (released, or its count raised) before the old object is deleted,
// so p = std::move(p->next) and p.reset(p->next.release()) are sound.
static bool isSafeCXXOwnerReplace(const FunctionDecl *FD) {
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  return MD && isInStlNamespace(MD) && MD->getParent()->getIdentifier() &&
         (MD->getParent()->getName() == "unique_ptr" ||
          MD->getParent()->getName() == "shared_ptr") &&
         (MD->getOverloadedOperator() == OO_Equal ||
          (MD->getIdentifier() && MD->getName() == "reset"));
}

// A lambda that captures by reference: like a view class, a call (its
// operator() is const) can write through every capture. So can one that
// captures this, or a copy of a view (*this in a view class's method).
static bool isSafeCXXBorrowingClosure(const CXXRecordDecl *RD) {
  return RD && RD->isLambda() &&
         llvm::any_of(RD->fields(), [](const FieldDecl *F) {
           QualType T = F->getType();
           return T->isReferenceType() || T->isPointerType() ||
                  (isPointerLikeType(T) && !isSafeCXXReadOnlyView(T));
         });
}

// std::format, std::print and std::println take their arguments as Args&&,
// but only read the ones the library formats itself: a scalar, a std::string
// or a std::string_view. A user-written std::formatter may take its argument
// by mutable reference and change it mid-call, so other types keep the rule.
static bool isSafeCXXReadOnlyFormatArg(const FunctionDecl &FD,
                                       const ParmVarDecl &P) {
  if (!isInStlNamespace(&FD) || !FD.getIdentifier() ||
      !llvm::is_contained({"format", "print", "println"}, FD.getName()))
    return false;
  QualType T = P.getType().getNonReferenceType().getUnqualifiedType();
  if (T->isScalarType())
    return !T->isAnyPointerType();
  const auto *RD = T->getAsCXXRecordDecl();
  return RD && isInStlNamespace(RD) && RD->getIdentifier() &&
         (RD->getName() == "basic_string" ||
          RD->getName() == "basic_string_view");
}

// std::span<T>(v): the range constructor takes R&&, so a non-const container
// binds to a non-const reference, but [span.cons] says it only initializes
// data_ with ranges::data(r) and size_ with ranges::size(r): it never moves or
// frees what the range holds, so building the span invalidates no borrow of
// the container. Writes made later through the span are the span's own calls
// and are checked there. Only for the library's own containers, whose data()
// and size() are the library's.
static bool buildsSpanOfContainer(const FunctionDecl *FD,
                                  ArrayRef<const Expr *> Args, unsigned I) {
  const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
  const auto *Span =
      Ctor ? dyn_cast<ClassTemplateSpecializationDecl>(Ctor->getParent())
           : nullptr;
  if (!Span || !isInStlNamespace(Span) || !Span->getIdentifier() ||
      Span->getName() != "span" || Span->getTemplateArgs().size() == 0 ||
      Span->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
    return false;
  const auto *RD = Args[I]
                       ->getType()
                       .getNonReferenceType()
                       .getCanonicalType()
                       ->getAsCXXRecordDecl();
  return RD && isInStlNamespace(RD) && RD->getIdentifier() &&
         llvm::is_contained({"vector", "array", "basic_string", "span"},
                            RD->getName());
}

// span<const T>(v) also only reads the elements, so for the overlap check the
// container is a shared borrow. A writable span stays a mutable one.
static bool readsForConstSpan(const FunctionDecl *FD,
                              ArrayRef<const Expr *> Args, unsigned I) {
  return buildsSpanOfContainer(FD, Args, I) &&
         cast<ClassTemplateSpecializationDecl>(
             cast<CXXConstructorDecl>(FD)->getParent())
             ->getTemplateArgs()[0]
             .getAsType()
             .isConstQualified();
}

// isInPlaceTransform with the call's arguments lined up with FD's parameters.
static bool isInPlaceTransformCall(const FunctionDecl *FD,
                                   ArrayRef<const Expr *> Args) {
  llvm::SmallVector<const Expr *, 6> ParamArgs(FD->getNumParams(), nullptr);
  for (unsigned I = 0; I < Args.size(); ++I)
    if (const ParmVarDecl *P = getParamForArg(*FD, I))
      ParamArgs[P->getFunctionScopeIndex()] = Args[I];
  return isInPlaceTransform(FD, ParamArgs);
}

// A value with no borrow anywhere inside: a scalar, or a class whose parts
// own their memory (see elementOwnsItsMemory).
static bool isOwnedValueType(QualType T) {
  T = T.getNonReferenceType();
  if (isPointerLikeType(T) || isLibraryIteratorType(T))
    return false;
  llvm::SmallPtrSet<const Type *, 8> Seen;
  return elementOwnsItsMemory(T, Seen);
}

static int copiedValueArg(const FunctionDecl *FD, ArrayRef<const Expr *> Args);

// A capture by non-const reference of an object with an inside (Sema allows
// one only in a lambda given straight to a standard algorithm).
static bool isChangingCapture(const LambdaCapture &C) {
  if (C.getCaptureKind() != LCK_ByRef || !C.capturesVariable())
    return false;
  QualType T = C.getCapturedVar()->getType().getNonReferenceType();
  return !T.isConstQualified() && !T->isScalarType();
}
static bool changesCaptures(const LambdaExpr *LE) {
  return llvm::any_of(LE->captures(), isChangingCapture);
}

// Library calls whose arguments the standard lets alias in one known way;
// the checker then allows exactly that way (LifetimeChecker::aliasAllowed).
static void markLibraryAliases(const FunctionDecl *FD,
                               ArrayRef<const Expr *> Args,
                               MutableArrayRef<SafeCXXCallFact::Arg> Out) {
  using LA = SafeCXXCallFact::LibraryAlias;
  if (!isInStlNamespace(FD) || !FD->getIdentifier())
    return;
  auto EntryOf = [&](const Expr *E) -> SafeCXXCallFact::Arg * {
    SafeCXXCallFact::Arg *Found = nullptr;
    for (SafeCXXCallFact::Arg &A : Out)
      if (A.E == E) {
        if (Found)
          return nullptr;
        Found = &A;
      }
    return Found;
  };
  StringRef N = FD->getName();
  // std::swap(a, b) and a.swap(b) exchange two values of one type; they are
  // defined when a and b are the same object ([utility.swap] requires only
  // move construction and assignment; [swappable.requirements] lets t and u
  // name one object), and exchanging two elements moves nothing their
  // container owns. Two arguments that are equal places or apart are fine;
  // one inside the other (swap(v, v[0].children)) is not, and the checker
  // refuses that shape.
  if (N == "swap" && Args.size() == 2 && Args[0]->isGLValue() &&
      Args[1]->isGLValue()) {
    QualType A = Args[0]->getType().getCanonicalType().getUnqualifiedType();
    QualType B = Args[1]->getType().getCanonicalType().getUnqualifiedType();
    if (A == B && isOwnedValueType(A)) {
      SafeCXXCallFact::Arg *X = EntryOf(Args[0]), *Y = EntryOf(Args[1]);
      if (X && Y) {
        X->Alias = LA::Exchange;
        Y->Alias = LA::Exchange;
      }
    }
  }
  if (int V = copiedValueArg(FD, Args); V >= 0)
    if (SafeCXXCallFact::Arg *X = EntryOf(Args[V]))
      X->Alias = LA::CopiedValue;
}

// v.push_back(v[0]), emplace_back, insert(pos, v[0]), emplace(pos, v[0]):
// [sequence.reqmts] and [vector.modifiers] require these to work when the
// argument is an element of the container (LWG 526 and 2164; libc++ builds
// the new element before it moves the old ones). Only one value given by
// lvalue (the library may assume an rvalue argument aliases nothing,
// [res.on.arguments]), of the container's value type, owning its memory.
// The index of that value in Args, or -1.
static int copiedValueArg(const FunctionDecl *FD,
                          ArrayRef<const Expr *> Args) {
  if (!isInStlNamespace(FD) || !FD->getIdentifier())
    return -1;
  StringRef N = FD->getName();
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  const auto *C = MD ? dyn_cast<ClassTemplateSpecializationDecl>(
                           MD->getParent())
                     : nullptr;
  if (!C || !hasImplicitObjectArg(*MD) || !C->getIdentifier() ||
      (C->getName() != "vector" && C->getName() != "deque") ||
      C->getTemplateArgs().size() == 0 ||
      C->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
    return -1;
  unsigned Value;
  if ((N == "push_back" || N == "emplace_back") && Args.size() == 2)
    Value = 1;
  else if ((N == "insert" || N == "emplace") && Args.size() == 3)
    Value = 2;
  else
    return -1;
  QualType T = C->getTemplateArgs()[0].getAsType().getCanonicalType();
  QualType A = Args[Value]->getType().getCanonicalType().getUnqualifiedType();
  if (!Args[Value]->isLValue() || A != T.getUnqualifiedType() ||
      !isOwnedValueType(T))
    return -1;
  return Value;
}

// A lambda given to a standard algorithm that changes what it captures by
// reference ([algorithms.requirements]: the algorithm calls it only before
// it returns and keeps no copy, so each capture is a borrow for the call).
// Each such place is a mutable argument of the call, so it may overlap no
// other argument, nothing inside one (Inner) and no other capture; the other
// captures are what the lambda holds, read while it runs.
void FactsGenerator::addAlgorithmCaptures(
    const LambdaExpr *LE, llvm::SmallVectorImpl<SafeCXXCallFact::Arg> &Out) {
  using K = SafeCXXCallFact::ArgKind;
  auto Init = LE->capture_init_begin();
  for (const LambdaCapture &C : LE->captures()) {
    const Expr *E = *Init++;
    OriginList *L = E ? getOriginsList(*E) : nullptr;
    if (!L)
      continue;
    if (isChangingCapture(C)) {
      SafeCXXCallFact::Arg A{L->getOuterOriginID(), E, K::Mutable, -1,
                             false, false, false};
      A.Alias = SafeCXXCallFact::LibraryAlias::Capture;
      Out.push_back(A);
      continue;
    }
    // A copy holds what the variable holds, not the variable.
    if (C.getCaptureKind() == LCK_ByCopy && E->isGLValue())
      L = L->peelOuterOrigin();
    for (; L; L = L->peelOuterOrigin())
      Out.push_back(
          {L->getOuterOriginID(), E, K::Shared, -1, false, false, false});
  }
}

void FactsGenerator::handleSafeCXXCallArgs(const Expr *Call,
                                           const FunctionDecl *FD,
                                           ArrayRef<const Expr *> Args) {
  using K = SafeCXXCallFact::ArgKind;
  if (isSafeCXXOwnerReplace(FD))
    return;
  // vector<string>(argv, argv + argc): the two ends of main's argument array,
  // only read. Its pointers are not library iterators, so nothing pairs them.
  if (isa<CXXConstructExpr>(Call) && Args.size() == 2 &&
      isMainArgvRange(Args[0], Args[1]))
    return;
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  bool Library = isInStlNamespace(FD);
  llvm::SmallVector<SafeCXXCallFact::Arg, 4> Out;
  llvm::SmallVector<LibraryParam, 8> ParamRoles = getLibraryParamRoles(FD);
  // A function outside the library may use any two iterators of one
  // container type as a range: sort(first, last), (first, n, last),
  // (first, middle, last), an iterator next to a const_iterator. Its body may
  // be in a file that is not checked, so all its iterators of one container
  // type must come from one container: the first is taken as a range's begin
  // and every later one as an end of that range.
  if (!Library) {
    llvm::StringMap<unsigned> Groups;
    PrintingPolicy PP(AC.getASTContext().getLangOpts());
    for (unsigned I = 0; I < FD->getNumParams(); ++I) {
      QualType T = FD->getParamDecl(I)
                       ->getType()
                       .getNonReferenceType()
                       .getUnqualifiedType()
                       .getCanonicalType();
      if (!isLibraryIteratorType(T))
        continue;
      // iterator and const_iterator differ only in a const on the element.
      std::string Key = T.getAsString(PP);
      for (size_t P; (P = Key.find("const ")) != std::string::npos;)
        Key.erase(P, 6);
      auto [It, New] = Groups.try_emplace(Key, Groups.size());
      ParamRoles[I] = {New ? LibraryParamRole::RangeBegin
                           : LibraryParamRole::RangeEnd,
                       It->second};
    }
  }
  // The role of each argument in Out.
  llvm::SmallVector<LibraryParam, 4> Roles;
  // condition_variable(_any)::wait(lock, pred): the predicate runs with the
  // lock held, between the waits; it is no second name for the cv.
  bool CVWait = MD && Library && MD->getParent()->getIdentifier() &&
                (MD->getParent()->getName() == "condition_variable_any" ||
                 MD->getParent()->getName() == "condition_variable");
  int Object = -1;
  for (unsigned I = 0; I < Args.size(); ++I) {
    if (CVWait && isa<LambdaExpr>(Args[I]->IgnoreImplicit()))
      continue;
    // A sink appends to its container: to the overlap check it is the
    // container passed by mutable reference.
    if (const Expr *T = sinkTarget(Args[I])) {
      if (OriginList *TL = getOriginsList(*T)) {
        Out.push_back(
            {TL->getOuterOriginID(), T, K::Mutable, -1, false, true, true});
        Roles.push_back(LibraryParam());
      }
      continue;
    }
    OriginList *L = getOriginsList(*Args[I]);
    if (!L)
      continue;
    const ParmVarDecl *P = getParamForArg(*FD, I);
    K Kind;
    if (!P) {
      if (!MD || I != 0 || !hasImplicitObjectArg(*MD))
        continue;
      Kind = MD->isConst() || isSafeCXXElementAccessor(*MD) ? K::Shared
                                                            : K::Mutable;
      // An __unsafe class object is an object of its own and a holder of
      // borrows (T13): compare the object, then what it borrows, which its
      // member may change (h.extend(v) where h holds &v), as a reference
      // parameter of that class is compared.
      if (isSafeCXXTrustedClass(MD->getParent()) &&
          (Args[I]->isGLValue() || Args[I]->getType()->isPointerType()) &&
          L->peelOuterOrigin()) {
        Out.push_back(
            {L->getOuterOriginID(), Args[I], Kind, -1, false, false, false});
        Roles.push_back(LibraryParam());
        L = L->peelOuterOrigin();
      }
      // A view class's call writes through what it borrows: compare that.
      // One whose fields only read (a class holding a string_view) cannot.
      if (isSafeCXXViewClass(MD->getParent()) ||
          isSafeCXXBorrowingClosure(MD->getParent())) {
        Kind =
            isSafeCXXViewClass(MD->getParent()) &&
                    isSafeCXXReadOnlyView(
                        AC.getASTContext().getCanonicalTagType(MD->getParent()))
                ? K::Shared
                : K::Mutable;
        if (Args[I]->isGLValue() && L->peelOuterOrigin())
          L = L->peelOuterOrigin();
      }
      Object = Out.size();
    } else {
      QualType T = P->getType();
      QualType U = T.getNonReferenceType();
      // Every type has a shape (getSafeCXXBorrowShape); the cases below
      // cover all of them, the worst case for one of unknown shape.
      SafeCXXBorrowShape Shape = getSafeCXXBorrowShape(U);
      // A library member that forwards an argument (emplace_back(Args&&...),
      // optional's in_place constructor) hands it to a constructor of the
      // element, which may be a user view class that writes through it. So
      // two forwarded views are compared like the arguments of that
      // constructor, which the call never shows.
      bool ViewsWrite = mayWriteThroughViews(FD) || isForwardingParam(*FD, P);
      if (const auto *LE = dyn_cast<LambdaExpr>(Args[I]->IgnoreImplicit());
          LE && Library && changesCaptures(LE)) {
        addAlgorithmCaptures(LE, Out);
        while (Roles.size() < Out.size())
          Roles.push_back(LibraryParam());
        continue;
      }
      if (Shape == SafeCXXBorrowShape::Closure) {
        // A lambda's captures are borrows the callee may read while it
        // writes through the other arguments. A named one that captures by
        // reference may also write through them each time it is called.
        Kind = isSafeCXXBorrowingClosure(U->getAsCXXRecordDecl()) &&
                       !isa<LambdaExpr>(Args[I]->IgnoreImplicit())
                   ? K::Mutable
                   : K::Shared;
        if (T->isReferenceType() && Args[I]->isGLValue() &&
            L->peelOuterOrigin())
          L = L->peelOuterOrigin();
      } else if (T->isReferenceType() && isPointerLikeType(U)) {
        // An __unsafe class object is also an object of its own, which a
        // non-const reference may change (f(b, b), b.Test(b)): compare it
        // too, then what it borrows below.
        if (isSafeCXXTrustedClass(
                T.getNonReferenceType()->getAsCXXRecordDecl()) &&
            Args[I]->isGLValue()) {
          Out.push_back({L->getOuterOriginID(), Args[I],
                         T.getNonReferenceType().isConstQualified()
                             ? K::Shared
                             : K::Mutable,
                         -1, false, false, false});
          Roles.push_back(LibraryParam());
        }
        // const span<T>& still writes through: judge by what it points at.
        Kind = isSafeCXXReadOnlyView(T.getNonReferenceType()) ||
                       !ViewsWrite
                   ? K::Shared
                   : K::Mutable;
        if (Args[I]->isGLValue() && L->peelOuterOrigin())
          L = L->peelOuterOrigin();
        // An end of a user function's range, taken by reference.
        if (!Library && ParamRoles[P->getFunctionScopeIndex()].Role !=
                            LibraryParamRole::None)
          Kind = K::Other;
      } else if (Shape == SafeCXXBorrowShape::ViewContainer &&
                 holdsSeveralWritableOwningViews(U)) {
        // A container of writable views writes through its elements however
        // it is passed (by value, by const reference): its copy or a const
        // view of it still holds spans the callee can grow memory through.
        // So it is a mutable argument, compared with every other argument by
        // what its elements borrow.
        Kind = K::Mutable;
        if (T->isReferenceType() && Args[I]->isGLValue() &&
            L->peelOuterOrigin())
          L = L->peelOuterOrigin();
      } else if (QualType CV = U; Shape == SafeCXXBorrowShape::ViewContainer) {
        // Any other std container or optional of views: what its elements
        // borrow is compared with every other argument, in both directions
        // (the parent or a child of another argument's borrow). It writes
        // through them unless every element view only reads. Taken by
        // reference, the container itself is compared too.
        if (T->isReferenceType() && Args[I]->isGLValue() &&
            L->peelOuterOrigin()) {
          Out.push_back({L->getOuterOriginID(), Args[I],
                         CV.isConstQualified() ? K::Shared : K::Mutable, -1,
                         false, false, false});
          Roles.push_back(LibraryParam());
        }
        Kind = isSafeCXXReadOnlyView(CV) || !ViewsWrite
                   ? K::Shared
                   : K::Mutable;
        if (Args[I]->isGLValue() && L->peelOuterOrigin())
          L = L->peelOuterOrigin();
      } else if (T->isReferenceType() || T->isPointerType()) {
        Kind = T->getPointeeType().isConstQualified() ||
                       isSafeCXXReadOnlyFormatArg(*FD, *P) ||
                       readsForConstSpan(FD, Args, I)
                   ? K::Shared
                   : K::Mutable;
      } else {
        switch (Shape) {
        case SafeCXXBorrowShape::Iterator:
          if (!Library) {
            if (ParamRoles[P->getFunctionScopeIndex()].Role ==
                LibraryParamRole::None)
              continue;
            Kind = K::Other;
          } else
            Kind = isSafeCXXPositionArg(FD, I) && Object >= 0 ? K::Position
                                                              : K::Other;
          break;
        case SafeCXXBorrowShape::View:
        case SafeCXXBorrowShape::Pointer:
          // A view or iterator by value can write through itself unless what
          // it points at is const (span<const T>, string_view,
          // const_iterator).
          Kind = isSafeCXXReadOnlyView(T) || !ViewsWrite
                     ? K::Shared
                     : K::Mutable;
          break;
        case SafeCXXBorrowShape::Unknown:
          // A value of no shape above that still holds a borrow: the callee
          // may write through anything it borrows, so compare it as a
          // mutable argument rather than not at all.
          Kind = K::Mutable;
          break;
        case SafeCXXBorrowShape::None:
          continue;
        case SafeCXXBorrowShape::Reference:
        case SafeCXXBorrowShape::Closure:
        case SafeCXXBorrowShape::ViewContainer:
          llvm_unreachable("handled above");
        }
      }
    }
    bool SameVar = false;
    if (Kind == K::Position && Object >= 0)
      if (const auto *ODRE =
              dyn_cast<DeclRefExpr>(Out[Object].E->IgnoreParenImpCasts()))
        SameVar =
            rangeBaseVar(Args[I]) && rangeBaseVar(Args[I]) == ODRE->getDecl();
    // An algorithm writes through an output iterator, and through its input
    // iterators only if it changes elements in place.
    StringRef Alg = libraryAlgorithmName(FD);
    LibraryParam Role = P && P->getFunctionScopeIndex() < ParamRoles.size()
                            ? ParamRoles[P->getFunctionScopeIndex()]
                            : LibraryParam();
    bool Output = Role.Role == LibraryParamRole::Output;
    bool Writes = (Kind == K::Other || Kind == K::Position) &&
                  !isSafeCXXReadOnlyView(Args[I]->getType()) &&
                  (Alg.empty() || Output || algorithmWritesInputs(FD, Args));
    Out.push_back(
        {L->getOuterOriginID(), Args[I], Kind, -1, SameVar, Writes, Output});
    Roles.push_back(Role);
  }
  // A user function's body assumes its iterators of one container type alias
  // (it may be passed both ends of one range), so they need not be apart at
  // the call. A view class constructor is the exception: it stores them in
  // fields its methods take to be apart.
  const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
  bool StoresIterators = !Library && Ctor &&
                         (isSafeCXXViewClass(Ctor->getParent()) ||
                          isSafeCXXTrustedClass(Ctor->getParent()));
  if (!Library)
    for (unsigned I = 0; I < Out.size(); ++I)
      if (Out[I].K == K::Other &&
          (Roles[I].Role == LibraryParamRole::RangeBegin ||
           Roles[I].Role == LibraryParamRole::RangeEnd)) {
        Out[I].Range = Roles[I].Range;
        Out[I].Stored = StoresIterators;
      }
  // The two ends of each input range (first, last; first2, last2).
  for (unsigned I = 0; I < Out.size(); ++I) {
    if (Out[I].K != K::Other || Roles[I].Role != LibraryParamRole::RangeEnd)
      continue;
    for (unsigned J = 0; J < Out.size(); ++J)
      if (Out[J].K == K::Other &&
          Roles[J].Role == LibraryParamRole::RangeBegin &&
          Roles[J].Range == Roles[I].Range) {
        Out[I].K = K::RangeEnd;
        Out[I].Partner = J;
        const VarDecl *A = rangeBaseVar(Out[I].E), *B = rangeBaseVar(Out[J].E);
        Out[I].SameVar = A && A == B;
      }
  }
  // An input iterator that is neither end of a named range (rotate_copy's
  // middle, replace's j1/j2) must come from the same container as the first
  // input: pair it with the first unpaired input before it.
  // A user function's iterators were grouped by container type above.
  int FirstInput = -1;
  for (unsigned I = 0; I < Out.size() && Library; ++I) {
    if (Out[I].K != K::Other || Out[I].Output)
      continue;
    bool IsPartner = false;
    for (unsigned J = 0; J < Out.size(); ++J)
      IsPartner |= Out[J].K == K::RangeEnd && Out[J].Partner == (int)I;
    if (FirstInput < 0 || IsPartner) {
      if (FirstInput < 0)
        FirstInput = I;
      continue;
    }
    Out[I].K = K::RangeEnd;
    Out[I].Partner = FirstInput;
    const VarDecl *A = rangeBaseVar(Out[I].E),
                  *B = rangeBaseVar(Out[FirstInput].E);
    Out[I].SameVar = A && A == B;
  }
  // transform(X.begin(), X.end(), X.begin(), op), ranges::transform(X,
  // X.begin(), op): the output may overlap the input it is written over.
  if (Library && isInPlaceTransformCall(FD, Args))
    for (unsigned I = 0; I < Out.size(); ++I) {
      const ParmVarDecl *P = nullptr;
      for (unsigned J = 0; J < Args.size() && !P; ++J)
        if (Args[J] == Out[I].E)
          P = getParamForArg(*FD, J);
      if (P && (P->getFunctionScopeIndex() == 0 ||
                Roles[I].Role == LibraryParamRole::Output ||
                Roles[I].Role == LibraryParamRole::RangeEnd))
        Out[I].InPlace = true;
    }
  markLibraryAliases(FD, Args, Out);
  // Everything the other arguments hold inside them, against the places a
  // lambda changes through its captures.
  if (llvm::any_of(Out, [](const SafeCXXCallFact::Arg &A) {
        return A.Alias == SafeCXXCallFact::LibraryAlias::Capture;
      }))
    for (const Expr *A : Args) {
      if (isa<LambdaExpr>(A->IgnoreImplicit()))
        continue;
      OriginList *L = getOriginsList(*A);
      for (L = L ? L->peelOuterOrigin() : nullptr; L; L = L->peelOuterOrigin()) {
        SafeCXXCallFact::Arg In{L->getOuterOriginID(), A, K::Shared, -1,
                                false, false, false};
        In.Alias = SafeCXXCallFact::LibraryAlias::Inner;
        Out.push_back(In);
      }
    }
  if (Out.size() < 2 && Object < 0)
    return;
  CurrentBlockFacts.push_back(FactMgr.createFact<SafeCXXCallFact>(
      Call, FactMgr.copyArray<SafeCXXCallFact::Arg>(Out), Object));
}

void FactsGenerator::VisitDeclRefExpr(const DeclRefExpr *DRE) {
  // Safe C++: a structured binding names a part of a hidden variable: a field
  // of it, or (for a tuple-like type) what a hidden reference initialized
  // from get<I> refers to. It borrows that part, like the expression it
  // stands for.
  // Safe C++: a catch handler's reference names the exception object, which
  // lives only until the handler ends (its expiry is issued for the
  // variable), so naming it borrows the variable as for a local.
  if (AC.getASTContext().getLangOpts().SafeCXX)
    if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl());
        VD && VD->isExceptionVariable() && VD->getType()->isReferenceType()) {
      if (OriginList *List = getOriginsList(*DRE)) {
        const Loan *L = createLoan(FactMgr, *VD, DRE);
        CurrentBlockFacts.push_back(FactMgr.createFact<IssueFact>(
            L->getID(), List->getOuterOriginID()));
      }
      return;
    }
  // Safe C++: a reference variable of the enclosing function, named in a
  // lambda's body, starts with no loans here (its initializer is in the
  // other function). Naming it borrows the object it refers to, as naming a
  // captured local does, so a change to that object through it ends borrows
  // taken from it earlier in the body.
  if (AC.getASTContext().getLangOpts().SafeCXX &&
      DRE->refersToEnclosingVariableOrCapture())
    if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl());
        VD && VD->getType()->isReferenceType()) {
      if (OriginList *List = getOriginsList(*DRE)) {
        const Loan *L = createLoan(FactMgr, *VD, DRE);
        CurrentBlockFacts.push_back(FactMgr.createFact<IssueFact>(
            L->getID(), List->getOuterOriginID()));
      }
      return;
    }
  if (AC.getASTContext().getLangOpts().SafeCXX)
    if (const auto *BD = dyn_cast<BindingDecl>(DRE->getDecl())) {
      OriginList *Dst = getOriginsList(*DRE);
      if (!Dst)
        return;
      // A struct binding is a field; a tuple-like one (get<I>, whose hidden
      // reference the CFG does not show) is some part of the holder.
      const auto *Holder = dyn_cast_or_null<VarDecl>(BD->getDecomposedDecl());
      const auto *ME = dyn_cast_or_null<MemberExpr>(BD->getBinding());
      const auto *Field =
          ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
      if (!Holder)
        return;
      // Naming the binding reads what it borrows, even for an int.
      if (Holder->getType()->isReferenceType()) {
        if (OriginList *Src = FactMgr.getOriginMgr().getOrCreateList(Holder))
          CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
              Dst->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/true,
              /*Interior=*/!Field, Field, /*AnyDepth=*/!Field));
        CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(*DRE, Dst));
        return;
      }
      const Loan *L = createLoan(FactMgr, *Holder, DRE);
      LoanID Part = FactMgr.getLoanMgr().getExtendedLoan(
          L->getID(),
          Field ? PathElement::getField(*Field) : PathElement::getInterior());
      CurrentBlockFacts.push_back(
          FactMgr.createFact<IssueFact>(Part, Dst->getOuterOriginID()));
      return;
    }
  // Skip function references as their lifetimes are not interesting. Skip non
  // GLValues (like EnumConstants).
  if (DRE->getFoundDecl()->isFunctionOrFunctionTemplate() || !DRE->isGLValue())
    return;
  // For all declarations with storage (non-references), we issue a loan
  // representing the borrow of the variable's storage itself.
  //
  // Examples:
  //   - `int x; x` issues loan to x's storage
  //   - `int* p; p` issues loan to p's storage (the pointer variable)
  //   - `View v; v` issues loan to v's storage (the view object)
  //   - `int& r = x; r` issues no loan (r has no storage, it's an alias to x)
  if (doesDeclHaveStorage(DRE->getDecl())) {
    const Loan *L = createLoan(FactMgr, *DRE->getDecl(), DRE);
    assert(L);
    OriginList *List = getOriginsList(*DRE);
    assert(List &&
           "gl-value DRE of non-pointer type should have an origin list");
    // This loan specifically tracks borrowing the variable's storage location
    // itself and is issued to outermost origin (List->OID).
    CurrentBlockFacts.push_back(
        FactMgr.createFact<IssueFact>(L->getID(), List->getOuterOriginID()));
  }
}

void FactsGenerator::VisitCXXConstructExpr(const CXXConstructExpr *CCE) {
  // Safe C++: a copy or move may run an __unsafe class's own copy or move
  // constructor, which may change what the source borrows (T10), even from
  // a const source, also inside a library copy (optional<T>(o)).
  if (AC.getASTContext().getLangOpts().SafeCXX &&
      CCE->getConstructor()->isCopyOrMoveConstructor() &&
      CCE->getNumArgs() >= 1 && mayRunTrustedSpecialMembers(CCE->getType())) {
    const Expr *Src = CCE->getArg(0);
    // From the object itself too: a mutable field may change.
    OriginList *L = getOriginsList(*Src);
    for (; L; L = L->peelOuterOrigin())
      CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
          L->getOuterOriginID(), CCE, /*InteriorOnly=*/true));
  }
  if (isGslPointerType(CCE->getType())) {
    handleGSLPointerConstruction(CCE);
    return;
  }
  // For defaulted (implicit or `= default`) copy/move constructors, propagate
  // origins directly. User-defined copy/move constructors are not handled here
  // as they have opaque semantics.
  if (CCE->getConstructor()->isCopyOrMoveConstructor() &&
      CCE->getConstructor()->isDefaulted() && CCE->getNumArgs() == 1 &&
      hasOrigins(CCE->getType())) {
    const Expr *Arg = CCE->getArg(0);
    if (OriginList *ArgList = readValue(Arg)) {
      flow(getOriginsList(*CCE), ArgList, /*Kill=*/true);
      return;
    }
  }
  // Standard library callable wrappers (e.g., std::function) propagate the
  // stored lambda's origins.
  if (const auto *RD = CCE->getType()->getAsCXXRecordDecl();
      RD && isStdCallableWrapperType(RD) && CCE->getNumArgs() == 1) {
    const Expr *Arg = CCE->getArg(0);
    if (OriginList *ArgList = readValue(Arg)) {
      flow(getOriginsList(*CCE), ArgList, /*Kill=*/true);
      return;
    }
  }
  handleFunctionCall(CCE, /*IsGslConstruction=*/false);
}

void FactsGenerator::VisitCXXDefaultArgExpr(const CXXDefaultArgExpr *DAE) {
  // The CFG does not visit a default argument's expression (GH13757), but it
  // does expire the temporaries it materializes.
  // Issue the loan here, reported at the call.
  // FIXME: Model temporaries nested deeper in the default argument.
  const auto *MTE = dyn_cast<MaterializeTemporaryExpr>(
      DAE->getExpr()->IgnoreParenBaseCasts());
  OriginList *List = getOriginsList(*DAE);
  if (!MTE || !List)
    return;
  const Loan *L = createLoan(FactMgr, MTE, /*IssueExpr=*/DAE);
  CurrentBlockFacts.push_back(
      FactMgr.createFact<IssueFact>(L->getID(), List->getOuterOriginID()));
}

void FactsGenerator::VisitCXXDefaultInitExpr(const CXXDefaultInitExpr *DIE) {
  if (const Expr *Init = DIE->getExpr())
    killAndFlowOrigin(*DIE, *Init);
}

void FactsGenerator::handleCXXCtorInitializer(const CXXCtorInitializer *CII) {
  // Flows origins from the initializer expression to the field.
  // Example: `MyObj(std::string s) : view(s) {}`
  if (const FieldDecl *FD = CII->getAnyMember()) {
    killAndFlowOrigin(*FD, *CII->getInit());
    return;
  }
  if (!(CII->isBaseInitializer() || CII->isDelegatingInitializer()))
    return;
  if (!AC.getASTContext().getLangOpts().SafeCXX) {
    // A base or delegating initializer initializes the object itself.
    // Example: `Derived(std::string s) : BaseView(s) {}`
    if (OriginList *InitList = getOriginsList(*CII->getInit()))
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          (*FactMgr.getOriginMgr().getThisOrigins())->getOuterOriginID(),
          InitList->getOuterOriginID(), /*KillDest=*/false));
    return;
  }
  // Safe C++: a base or delegated-to constructor may keep what it is given
  // (T9), and that part of *this outlives this constructor as a field does,
  // so a by-value parameter or a temporary may not escape through it either.
  auto ThisOrigins = FactMgr.getOriginMgr().getThisOrigins();
  OriginList *Src = getOriginsList(*CII->getInit());
  if (!ThisOrigins || !Src)
    return;
  OriginList *Dst = (*ThisOrigins)->peelOuterOrigin();
  if (!Dst)
    return;
  if (CII->getInit()->isGLValue())
    Src = Src->peelOuterOrigin();
  // The base's origins need not line up with the whole object's: level by
  // level, and any deeper ones into the innermost level of *this.
  for (; Src; Src = Src->peelOuterOrigin()) {
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dst->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/false));
    if (OriginList *In = Dst->peelOuterOrigin())
      Dst = In;
  }
  BaseOrDelegatingEscape = true;
}

void FactsGenerator::VisitCXXMemberCallExpr(const CXXMemberCallExpr *MCE) {
  // Specifically for conversion operators,
  // like `std::string_view p = std::string{};`
  if (isGslPointerType(MCE->getType()) &&
      isa_and_present<CXXConversionDecl>(MCE->getCalleeDecl()) &&
      isGslOwnerType(MCE->getImplicitObjectArgument()->getType())) {
    handleFunctionCall(MCE, /*IsGslConstruction=*/true);
    return;
  }
  // Safe C++: v.operator=(t) is v = t and must rebind v's borrows. Through a
  // pointer (p->operator=(t), or operator=(t) in the class) Sema refuses it
  // for a view, as it does *p = t.
  if (AC.getASTContext().getLangOpts().SafeCXX) {
    if (auto A = getAssignmentOperands(MCE);
        A && !A->ThroughPointer && handleAssignmentCall(MCE, A->Obj, A->Src))
      return;
  } else if (const auto *ME = dyn_cast<MemberExpr>(MCE->getCallee());
             ME && !ME->isArrow() &&
             MCE->getMethodDecl()->getOverloadedOperator() == OO_Equal &&
             handleAssignmentCall(MCE, MCE->getImplicitObjectArgument(),
                                  MCE->getArg(0))) {
    // `a.operator=(b)` is `a = b`.
    return;
  }
  handleFunctionCall(MCE, /*IsGslConstruction=*/false);
}

void FactsGenerator::VisitMemberExpr(const MemberExpr *ME) {
  auto *MD = ME->getMemberDecl();
  if (const auto *VD = dyn_cast<VarDecl>(MD); VD && doesDeclHaveStorage(VD)) {
    // A static data member: borrow its storage, as for a DeclRefExpr.
    const Loan *L = createLoan(FactMgr, *VD, ME);
    OriginList *List = getOriginsList(*ME);
    assert(List && "gl-value static member should have an origin list");
    CurrentBlockFacts.push_back(
        FactMgr.createFact<IssueFact>(L->getID(), List->getOuterOriginID()));
    return;
  }
  // Safe C++: a [[clang::lifetime(p)]] field read from a value of a class
  // with lifetime parameters holds what that value borrows under p. A
  // reference field names that directly; a view or pointer field is stored
  // in the value and points there. Inside the class (this->f) each field has
  // its own origin instead.
  if (const auto *Field = dyn_cast<FieldDecl>(MD);
      Field && AC.getASTContext().getLangOpts().SafeCXX &&
      !isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()) &&
      isSafeCXXViewClass(dyn_cast<CXXRecordDecl>(Field->getParent()))) {
    std::optional<unsigned> Param = getFieldLifetimeParam(Field);
    OriginList *Dst = getOriginsList(*ME);
    OriginList *Src = getOriginsList(*ME->getBase());
    OriginList *Value = Src ? Src->peelOuterOrigin() : nullptr;
    if (Dst && Value) {
      // A field without a lifetime parameter (read by the class's own code
      // from another object of the class) holds what that object borrows,
      // anywhere inside, as its methods' results do.
      OriginID P = Param ? paramOrigin(Value->getOuterOriginID(), *Param)
                         : Value->getOuterOriginID();
      bool Inside = !Param;
      if (Field->getType()->isReferenceType()) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            Dst->getOuterOriginID(), P, /*Kill=*/true, Inside, nullptr,
            /*AnyDepth=*/Inside));
        return;
      }
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dst->getOuterOriginID(), Src->getOuterOriginID(),
          /*Kill=*/true, /*Interior=*/false, Field));
      for (OriginList *L = Dst->peelOuterOrigin(); L; L = L->peelOuterOrigin())
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            L->getOuterOriginID(), P, /*Kill=*/true, Inside, nullptr,
            /*AnyDepth=*/Inside));
      return;
    }
  }
  if (isa<FieldDecl>(MD) && doesDeclHaveStorage(MD)) {
    assert(ME->isGLValue() && "Field member should be GL value");
    OriginList *Dst = getOriginsList(*ME);
    assert(Dst && "Field member should have an origin list as it is GL value");
    OriginList *Src = getOriginsList(*ME->getBase());
    assert(Src && "Base expression should be a pointer/reference type");
    // The field's glvalue (outermost origin) holds the same loans as the base
    // expression.
    // Safe C++ keeps fields apart, so a change to s.a leaves borrows of s.b
    // alone and f(s.a, s.b) passes two different objects.
    const FieldDecl *Field = AC.getASTContext().getLangOpts().SafeCXX
                                 ? cast<FieldDecl>(MD)
                                 : nullptr;
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dst->getOuterOriginID(), Src->getOuterOriginID(),
        /*Kill=*/true, /*Interior=*/false, Field));
  }
}

void FactsGenerator::VisitCallExpr(const CallExpr *CE) {
  handleFunctionCall(CE);
}

void FactsGenerator::VisitCXXNullPtrLiteralExpr(
    const CXXNullPtrLiteralExpr *N) {
  /// TODO: Handle nullptr expr as a special 'null' loan. Uninitialized
  /// pointers can use the same type of loan.
  getOriginsList(*N);
}

void FactsGenerator::VisitCastExpr(const CastExpr *CE) {
  const Expr *SubExpr = CE->getSubExpr();
  // May be null: loading an `int` has no origins but still reads the operand.
  OriginList *Dest = getOriginsList(*CE);
  OriginList *Src = Dest ? getOriginsList(*SubExpr) : nullptr;

  switch (CE->getCastKind()) {
  case CK_LValueToRValue:
    // The result of an LValue-to-RValue cast on a pointer lvalue (like `q` in
    // `int *p, *q; p = q;`) should propagate the inner origin (what the pointer
    // points to), not the outer origin (the pointer's storage location).
    flow(Dest, readValue(SubExpr), /*Kill=*/true);
    return;
  case CK_NullToPointer:
    // TODO: Flow into them a null origin.
    return;
  case CK_NoOp:
  case CK_ConstructorConversion:
  case CK_UserDefinedConversion:
    flow(Dest, Src, /*Kill=*/true);
    return;
  case CK_Dynamic:
    // Reads the object's dynamic type.
    handleAccess(SubExpr);
    [[fallthrough]];
  case CK_UncheckedDerivedToBase:
  case CK_DerivedToBase:
  case CK_BaseToDerived:
    // The conversion cast doesn't change what it refers to, so preserve the
    // borrow if we can.
    // It is possible that the derived class and base class have different
    // gsl::Pointer annotations. Skip if their origin shape differ.
    if (Dest && Src && Dest->getLength() == Src->getLength())
      flow(Dest, Src, /*Kill=*/true);
    // Safe C++: the base is part of the same object, whatever it holds
    // (o.reset() is a method of std::optional's internal base).
    else if (Dest && Src && AC.getASTContext().getLangOpts().SafeCXX)
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dest->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/true));
    return;
  case CK_ArrayToPointerDecay:
    // va_arg(ap, array_type) is UB and does not provide addressable array
    // storage to model.
    if (!Dest || isa<VAArgExpr>(SubExpr->IgnoreParens()))
      return;
    assert(Src && "Array expression should have origins as it is GL value");
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dest->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/true));
    return;
  case CK_FunctionToPointerDecay:
  case CK_BuiltinFnToFnPtr:
    // Ignore function-to-pointer decays.
    return;
  case CK_BoundsSafetyPointerCast:
    // -fbounds-safety changes a pointer's bounds representation (e.g. a
    // __bidi_indexable local passed as __single), not what it points to.
  case CK_BitCast:
    // OriginLists for Src and Dst may differ here. For example when casting
    // from int** to void*
    if (Src && Dest && Dest->getLength() == Src->getLength())
      flow(Dest, Src, /*Kill=*/true);
    return;
  case CK_LValueToRValueBitCast:
  case CK_NonAtomicToAtomic:
  case CK_AtomicToNonAtomic: {
    // `__builtin_bit_cast`/`std::bit_cast` of a pointer, and
    // wrapping/unwrapping `_Atomic(T*)`, preserve the pointer value, so
    // propagate the borrow. readValue peels a glvalue operand's storage level
    // and records the read. A bit-cast that materializes a pointer from a
    // non-pointer representation has no matching source origin and is
    // untracked.
    OriginList *RVSrc = readValue(SubExpr);
    if (Dest && RVSrc && Dest->getLength() == RVSrc->getLength())
      flow(Dest, RVSrc, /*Kill=*/true);
    return;
  }
  default:
    return;
  }
}

void FactsGenerator::VisitUnaryOperator(const UnaryOperator *UO) {
  switch (UO->getOpcode()) {
  case UO_AddrOf: {
    const Expr *SubExpr = UO->getSubExpr();
    // Function addresses do not need lifetime tracking.
    if (SubExpr->getType()->isFunctionType())
      return;
    // Skip address-of on void expressions: GNU C permits them, but void itself
    // has no origins to track.
    if (IsCMode && SubExpr->getType()->isVoidType())
      return;
    assert(!SubExpr->getType()->isVoidType() &&
           "Taking address of void is not valid in C++");
    // The origin of an address-of expression (e.g., &x) is the origin of
    // its sub-expression (x). This fact will cause the dataflow analysis
    // to propagate any loans held by the sub-expression's origin to the
    // origin of this UnaryOperator expression.
    killAndFlowOrigin(*UO, *SubExpr);
    return;
  }
  case UO_Deref: {
    const Expr *SubExpr = UO->getSubExpr();
    killAndFlowOrigin(*UO, *SubExpr);
    return;
  }
  case UO_Plus: {
    // Unary plus on a pointer is the identity (`+p == p`), so the prvalue
    // result carries the operand's loans. Flow the operand's rvalue origins
    // (peeling storage only when the operand is itself a glvalue).
    if (!UO->getType()->isPointerType())
      return;
    const Expr *SubExpr = UO->getSubExpr();
    flow(getOriginsList(*UO), readValue(SubExpr), /*Kill=*/true);
    return;
  }
  case UO_PreInc:
  case UO_PostInc:
  case UO_PreDec:
  case UO_PostDec: {
    handleAccess(UO->getSubExpr());
    // Inc/dec keeps a pointer in the same allocation, so the result carries the
    // operand's loans. Peel the operand's storage origin when the *result* is a
    // prvalue (post-inc/dec, or any form in C).
    if (!UO->getType()->isPointerType())
      return;
    OriginList *SubList = getOriginsList(*UO->getSubExpr());
    flow(getOriginsList(*UO),
         UO->isGLValue() ? SubList : SubList->peelOuterOrigin(), /*Kill=*/true);
    return;
  }
  default:
    return;
  }
}

void FactsGenerator::VisitReturnStmt(const ReturnStmt *RS) {
  if (const Expr *RetExpr = RS->getRetValue()) {
    if (OriginList *List = getOriginsList(*RetExpr))
      for (OriginList *L = List; L != nullptr; L = L->peelOuterOrigin())
        EscapesInCurrentBlock.push_back(FactMgr.createFact<ReturnEscapeFact>(
            L->getOuterOriginID(), RetExpr));
  }
}

void FactsGenerator::handleAssignment(const Expr *TargetExpr,
                                      const Expr *LHSExpr,
                                      const Expr *RHSExpr) {
  // Outside Safe C++ keep upstream's reading: View{v} = x writes a temporary,
  // and seeing through it would warn on upstream's own tests. Safe C++ refuses
  // writes through such casts separately, so it may look through them here.
  LHSExpr = AC.getASTContext().getLangOpts().SafeCXX
                ? getSafeCXXWriteTarget(LHSExpr)
                : ignoreParensAndImpCasts(LHSExpr);
  handleAccess(LHSExpr);
  OriginList *RHSList = readValue(RHSExpr);
  OriginList *LHSList = nullptr;

  if (const auto *DRE_LHS = dyn_cast<DeclRefExpr>(LHSExpr)) {
    LHSList = getOriginsList(*DRE_LHS);
    assert(LHSList && "LHS is a DRE and should have an origin list");
  }
  // Handle assignment to member fields (e.g., `this->view = s` or `view = s`).
  // This enables detection of dangling fields when local values escape to
  // fields.
  if (const auto *ME_LHS = dyn_cast<MemberExpr>(LHSExpr)) {
    LHSList = getOriginsList(*ME_LHS);
    assert(LHSList && "LHS is a MemberExpr and should have an origin list");
  }
  // Safe C++: o.value() = t, *o = t, v[i] = t replace one element of a
  // container of views; the container now borrows what t does too. (Sema
  // allows such an assignment only through the container's variable.)
  if (!LHSList && RHSList && AC.getASTContext().getLangOpts().SafeCXX)
    if (const Expr *Obj = getSafeCXXElementContainer(LHSExpr)) {
      OriginList *Elems = getOriginsList(*Obj);
      while (Elems && Elems->getLength() > RHSList->getLength())
        Elems = Elems->peelOuterOrigin();
      // The old element's borrows stay in the origin, so a view replacing
      // itself (v[0] = v[0].subspan(1)) is refused too.
      if (Elems && Elems->getLength() == RHSList->getLength() &&
          holdsSeveralWritableOwningViews(Obj->getType()))
        checkMultiBorrowEntry(TargetExpr, Elems,
                              {{RHSList->getOuterOriginID(), RHSExpr,
                                SafeCXXCallFact::ViewEntry::Compare}});
      if (Elems && Elems->getLength() == RHSList->getLength())
        flow(Elems, RHSList, /*Kill=*/false);
      invalidateViewContainer(Obj, TargetExpr);
      return;
    }
  if (!LHSList)
    return;

  if (!RHSList) {
    // RHS has no tracked origins (e.g., assigning a callable without origins
    // to std::function). Clear loans of the destination.
    for (OriginList *LHSInner = LHSList->peelOuterOrigin(); LHSInner;
         LHSInner = LHSInner->peelOuterOrigin())
      CurrentBlockFacts.push_back(
          FactMgr.createFact<KillOriginFact>(LHSInner->getOuterOriginID()));
    return;
  }
  // Kill the old loans of the destination origin and flow the new loans
  // from the source origin. The LHS may have no value origins, e.g. a derived
  // class that is not a GSL pointer calling its GSL pointer base's operator=.
  OriginList *Dst = LHSList->peelOuterOrigin();
  if (Dst && Dst->getLength() == RHSList->getLength())
    flow(Dst, RHSList, /*Kill=*/true);
  else if (Dst)
    // A user-defined operator= may take another type, e.g. a GSL pointer
    // assigned from `int **`. Like construction from a raw pointer, flow only
    // the outermost origin.
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dst->getOuterOriginID(), RHSList->getOuterOriginID(), /*Kill=*/true));

  // A prvalue result (any assignment in C, or an operator= returning by value)
  // has the assigned value origins, not the LHS storage origin. An operator=
  // returning an unrelated type gets no origins from the LHS.
  if (!TargetExpr->isGLValue())
    LHSList = Dst;
  if (OriginList *Result = getOriginsList(*TargetExpr);
      Result && LHSList && Result->getLength() == LHSList->getLength())
    flow(Result, LHSList, /*Kill=*/true);
  // Safe C++: a reference to a view variable holds a copy of what the view
  // borrowed when the reference was made, so `const string_view &r = sv;
  // sv = s;` would leave r borrowing the old source. Assigning the view ends
  // every reference into it instead. Raw pointers are left out: their
  // assignment result is often tested (`(p = next()) != nullptr`).
  if (AC.getASTContext().getLangOpts().SafeCXX && isa<DeclRefExpr>(LHSExpr) &&
      LHSExpr->getType()->isRecordType())
    invalidateViewContainer(LHSExpr, TargetExpr);
}

void FactsGenerator::handlePointerArithmetic(const BinaryOperator *BO) {
  if (Expr *RHS = BO->getRHS(); RHS->getType()->isPointerType()) {
    killAndFlowOrigin(*BO, *RHS);
    return;
  }
  Expr *LHS = BO->getLHS();
  assert(LHS->getType()->isPointerType() &&
         "Pointer arithmetic must have a pointer operand");
  killAndFlowOrigin(*BO, *LHS);
}

void FactsGenerator::VisitBinaryOperator(const BinaryOperator *BO) {
  if (BO->getOpcode() == BO_PtrMemD || BO->getOpcode() == BO_PtrMemI) {
    // `obj.*pm` / `objptr->*pm` names a member of the object, so a borrow of it
    // borrows the object; flow the object's origin into the result. For `.*`
    // the object is the LHS; for `->*` it is the LHS pointer's pointee.
    //
    // Only the result's outer (storage) origin relates to the object: borrowing
    // the member borrows the object's storage. Deeper levels of the result (a
    // pointer/view member's own pointee) are the member's value, with no
    // counterpart in the object's origin -- so the lists may differ in length
    // and we flow just the top level, leaving the member's value untouched.
    OriginList *Dst = getOriginsList(*BO);
    OriginList *ObjSrc = BO->getOpcode() == BO_PtrMemD
                             ? getOriginsList(*BO->getLHS())
                             : readValue(BO->getLHS());
    if (Dst && ObjSrc)
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dst->getOuterOriginID(), ObjSrc->getOuterOriginID(), /*Kill=*/true));
    return;
  }
  if (BO->getOpcode() == BO_Comma) {
    killAndFlowOrigin(*BO, *BO->getRHS());
    return;
  }
  if (BO->isCompoundAssignmentOp()) {
    handleAccess(BO->getLHS());
    // A pointer compound additive assignment (`p += n`) carries the LHS's loans
    // like inc/dec above; in C the result is a prvalue, so peel its outer
    // (storage) origin.
    if (BO->getType()->isPointerType()) {
      OriginList *LHSList = getOriginsList(*BO->getLHS());
      flow(getOriginsList(*BO), IsCMode ? LHSList->peelOuterOrigin() : LHSList,
           /*Kill=*/true);
    }
    return;
  }
  if (BO->getType()->isPointerType() && BO->isAdditiveOp())
    handlePointerArithmetic(BO);
  if (BO->isAssignmentOp())
    handleAssignment(BO, BO->getLHS(), BO->getRHS());
  // TODO: Propagate origins for assignments through a dereference (`*p = q`).
}

static const CFGBlock *findPredBlockForExpr(const CFGBlock *MergeBlock,
                                            const Expr *ArmExpr) {
  if (!ArmExpr)
    return nullptr;
  const Expr *Target = ignoreParensAndImpCasts(ArmExpr);
  if (const auto *OVE = dyn_cast<OpaqueValueExpr>(Target))
    if (const Expr *Src = OVE->getSourceExpr())
      Target = ignoreParensAndImpCasts(Src);

  for (const CFGBlock *Pred : MergeBlock->preds()) {
    if (!Pred)
      continue;
    for (const CFGElement &Elt : *Pred)
      if (auto CS = Elt.getAs<CFGStmt>())
        if (const auto *E = dyn_cast<Expr>(CS->getStmt()))
          if (ignoreParensAndImpCasts(E) == Target)
            return Pred;
  }
  return nullptr;
}

/// Visits conditional operators (e.g., `cond ? a : b`).
///
/// To prevent liveness leakage across loop backedges (which causes false
/// positives like in `while (...) { int x; consume(cond ? &x : nullptr); }`),
/// we generate the flow facts in the respective predecessor blocks of the arms
/// rather than in the merge block. This ensures that the liveness of the
/// temporary origin from one arm does not propagate into the other arm's path.
void FactsGenerator::VisitAbstractConditionalOperator(
    const AbstractConditionalOperator *CO) {
  if (!hasOrigins(CO))
    return;

  const Expr *TrueExpr = CO->getTrueExpr();
  const Expr *FalseExpr = CO->getFalseExpr();

  if (const CFGBlock *TBPred = findPredBlockForExpr(CurrentBlock, TrueExpr))
    flow(getOriginsList(*CO), getOriginsList(*TrueExpr), /*Kill=*/true, TBPred);
  if (const CFGBlock *FBPred = findPredBlockForExpr(CurrentBlock, FalseExpr))
    flow(getOriginsList(*CO), getOriginsList(*FalseExpr), /*Kill=*/true,
         FBPred);
}

void FactsGenerator::VisitCXXOperatorCallExpr(const CXXOperatorCallExpr *OCE) {
  // Assignment operators have special "kill-then-propagate" semantics
  // and are handled separately.
  if (OCE->getOperator() == OO_Equal && OCE->getNumArgs() == 2 &&
      handleAssignmentCall(OCE, OCE->getArg(0), OCE->getArg(1)))
    return;

  handleFunctionCall(OCE);
}

bool FactsGenerator::handleAssignmentCall(const CallExpr *Call,
                                          const Expr *LHSExpr,
                                          const Expr *RHSExpr) {
  if (!hasOrigins(LHSExpr->getType()))
    return false;
  // Pointer-like types: assignment inherently propagates origins.
  QualType LHSTy = LHSExpr->getType();
  // Safe C++: a container of views may be assigned from anything its
  // elements can be built from (optional<string_view> = string), which
  // the library call handles.
  // An __unsafe class's assignment is its own code, called like its
  // other members.
  if (isSafeCXXViewContainer(LHSTy) ||
      isSafeCXXTrustedClass(LHSTy->getAsCXXRecordDecl())) {
    handleFunctionCall(Call);
    return true;
  }
  // A view class's own operator= other than a copy or move: Sema refuses it.
  // Taken as a call, since its argument need not have the view's shape.
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(Call->getDirectCallee());
      MD && isSafeCXXViewClass(MD->getParent()) && MD->isUserProvided() &&
      !MD->isCopyAssignmentOperator() && !MD->isMoveAssignmentOperator()) {
    handleFunctionCall(Call);
    return true;
  }
  if (LHSTy->isPointerOrReferenceType() || isGslPointerType(LHSTy) ||
      isGslOwnerType(LHSTy)) {
    handleAssignment(Call, LHSExpr, RHSExpr);
    return true;
  }
  // Standard library callable wrappers (e.g., std::function) can propagate
  // the stored lambda's origins.
  if (const auto *RD = LHSTy->getAsCXXRecordDecl();
      RD && isStdCallableWrapperType(RD)) {
    handleAssignment(Call, LHSExpr, RHSExpr);
    return true;
  }
  // Other tracked types: only defaulted operator= propagates origins.
  // User-defined operator= has opaque semantics, so don't handle them now.
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(Call->getDirectCallee());
      MD && MD->isDefaulted()) {
    handleAssignment(Call, LHSExpr, RHSExpr);
    return true;
  }
  return false;
}

// a != b, a < b written for operator== or operator<=>: the CFG visits the
// rewritten form (a call, or a comparison of its result) on its own, and this
// node's value is that form's value (Safe C++ only, like the other additions).
void FactsGenerator::VisitCXXRewrittenBinaryOperator(
    const CXXRewrittenBinaryOperator *RBO) {
  if (AC.getASTContext().getLangOpts().SafeCXX)
    flowThrough(RBO, RBO->getSemanticForm());
}

void FactsGenerator::VisitCXXFunctionalCastExpr(
    const CXXFunctionalCastExpr *FCE) {
  // Check if this is a test point marker. If so, we are done with this
  // expression.
  if (handleTestPoint(FCE))
    return;
  VisitCastExpr(FCE);
}

void FactsGenerator::VisitInitListExpr(const InitListExpr *ILE) {
  if (!hasOrigins(ILE))
    return;
  // Safe C++: std::array<Token, 2>{a, b} holds what every element borrows.
  if (AC.getASTContext().getLangOpts().SafeCXX &&
      isSafeCXXViewContainer(ILE->getType())) {
    OriginList *Dst = getOriginsList(*ILE);
    // Each element of an array of views that can write elements owning
    // memory is compared with every other (view-entry fact) before any flows.
    bool Several = holdsSeveralWritableOwningViews(ILE->getType());
    llvm::SmallVector<MultiBorrowSource, 4> Entries;
    llvm::SmallVector<std::pair<OriginList *, OriginList *>, 4> Flows;
    llvm::SmallVector<const Expr *, 8> Work(ILE->inits());
    while (!Work.empty()) {
      const Expr *Init = Work.pop_back_val();
      if (const auto *Sub = dyn_cast<InitListExpr>(Init->IgnoreParens())) {
        Work.append(Sub->inits().begin(), Sub->inits().end());
        continue;
      }
      OriginList *Src = getOriginsList(*Init);
      while (Src && Dst && Src->getLength() > Dst->getLength())
        Src = Src->peelOuterOrigin();
      if (!Src || !Dst || Src->getLength() != Dst->getLength())
        continue;
      Flows.push_back({Dst, Src});
      if (Several)
        Entries.push_back({Src->getOuterOriginID(), Init,
                           SafeCXXCallFact::ViewEntry::Pairwise});
    }
    // Work runs back to front; report at the later element.
    std::reverse(Entries.begin(), Entries.end());
    if (Entries.size() >= 2)
      checkMultiBorrowEntry(ILE, nullptr, Entries);
    for (auto [D, S] : Flows)
      flow(D, S, /*Kill=*/false);
    return;
  }
  // For list initialization with a single element, like `View{...}`, the
  // origin of the list itself is the origin of its single element.
  if (ILE->getNumInits() == 1) {
    // A type with origins may be list-initialized from an element with none
    // (e.g., an int). Only flow if the element carries any.
    if (!hasOrigins(ILE->getInit(0)))
      return;
    // Safe C++: View{span_of_views} has a shape that differs from the view
    // class's (Sema refuses such a field); keep going without a mismatch.
    OriginList *Dst = getOriginsList(*ILE);
    OriginList *Src = getOriginsList(*ILE->getInit(0));
    if (AC.getASTContext().getLangOpts().SafeCXX && Dst && Src &&
        Dst->getLength() != Src->getLength())
      return;
    killAndFlowOrigin(*ILE, *ILE->getInit(0));
  }
}

void FactsGenerator::VisitCXXStdInitializerListExpr(
    const CXXStdInitializerListExpr *E) {
  // Safe C++ tracks initializer_list as a view: it borrows the backing array.
  // Outside Safe C++ the list keeps its upstream behavior (no loan), which
  // the plain -Wlifetime-safety tests expect.
  if (!AC.getASTContext().getLangOpts().SafeCXX)
    return;
  OriginList *Dest = getOriginsList(*E);
  OriginList *Src = getOriginsList(*E->getSubExpr());
  if (Dest && Src)
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dest->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/true));
}

void FactsGenerator::VisitCXXBindTemporaryExpr(
    const CXXBindTemporaryExpr *BTE) {
  killAndFlowOrigin(*BTE, *BTE->getSubExpr());
}

void FactsGenerator::VisitMaterializeTemporaryExpr(
    const MaterializeTemporaryExpr *MTE) {
  assert(MTE->isGLValue());
  OriginList *MTEList = getOriginsList(*MTE);
  if (!MTEList)
    return;
  OriginList *SubExprList = getOriginsList(*MTE->getSubExpr());
  assert((!SubExprList ||
          MTEList->getLength() == (SubExprList->getLength() + 1)) &&
         "MTE top level origin should contain a loan to the MTE itself");

  OriginList *RValMTEList = MTEList->peelOuterOrigin();
  flow(RValMTEList, SubExprList, /*Kill=*/true);
  OriginID OuterMTEID = MTEList->getOuterOriginID();
  const Loan *L = createLoan(FactMgr, MTE);
  CurrentBlockFacts.push_back(
      FactMgr.createFact<IssueFact>(L->getID(), OuterMTEID));
  // A temporary extended to static or thread storage duration does not expire
  // within the function.
  // Thread termination is not modeled; a thread-local value used after its
  // thread exits is not diagnosed.
  if (MTE->getStorageDuration() == SD_Automatic)
    if (const ValueDecl *ExtendingDecl = MTE->getExtendingDecl())
      ExtendedTemporaries[ExtendingDecl].push_back(MTE);
}

void FactsGenerator::VisitLambdaExpr(const LambdaExpr *LE) {
  for (const LambdaCapture &C : LE->captures()) {
    if (C.capturesThis())
      FactMgr.setThisCapturedByLambda();
    else if (C.capturesVariable() && C.getCapturedVar()->isInitCapture()) {
      const Expr *Init = cast<VarDecl>(C.getCapturedVar())->getInit();
      if (!Init)
        continue;
      if (const auto *ME =
              dyn_cast<MemberExpr>(ignoreParensAndImpCasts(Init))) {
        if (const auto *FD = dyn_cast<FieldDecl>(ME->getMemberDecl()))
          FactMgr.addCapturedField(FD);
      }
    }
  }

  // The lambda gets a single merged origin that aggregates all captured
  // pointer-like origins. Currently we only need to detect whether the lambda
  // outlives any capture.
  OriginList *LambdaList = getOriginsList(*LE);
  if (!LambdaList)
    return;
  bool Kill = true;
  for (const Expr *Init : LE->capture_inits()) {
    if (!Init)
      continue;
    // The lambda body may dereference a capture to any depth.
    handleUse(Init);
    OriginList *InitList = getOriginsList(*Init);
    if (!InitList)
      continue;
    // FIXME: Consider flowing all origin levels once lambdas support more than
    // one origin. Currently only the outermost origin is flowed, so by-ref
    // captures like `[&p]` (where p is string_view) miss inner-level
    // invalidation.
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        LambdaList->getOuterOriginID(), InitList->getOuterOriginID(), Kill));
    Kill = false;
  }
}

void FactsGenerator::VisitArraySubscriptExpr(const ArraySubscriptExpr *ASE) {
  // Some C subscripts do not refer to addressable storage with origins, such as
  // GNU void-pointer subscripts and vector element extraction from rvalues.
  if (IsCMode && !ASE->isGLValue())
    return;
  assert(ASE->isGLValue() && "Array subscript should be a GL value");
  OriginList *Dst = getOriginsList(*ASE);
  assert(Dst && "Array subscript should have origins as it is a GL value");
  OriginList *Src = getOriginsList(*ASE->getBase());
  assert(Src && "Base of array subscript should have origins");
  CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
      Dst->getOuterOriginID(), Src->getOuterOriginID(), /*Kill=*/true));
}

bool FactsGenerator::handlePlacementNew(const CXXNewExpr *NE,
                                        OriginList *NewList) {
  // Model only the standard single-argument placement new form, where the
  // placement argument corresponds to a void* allocation-function parameter.
  // Other placement forms, such as std::nothrow, are not modeled as providing
  // storage for the returned pointer.
  if (NE->getNumPlacementArgs() != 1)
    return false;

  const FunctionDecl *OperatorNew = NE->getOperatorNew();
  if (OperatorNew->getNumParams() <= 1)
    return false;

  const auto *Arg =
      OperatorNew->getParamDecl(1)->getType()->getAs<PointerType>();
  if (!Arg || !Arg->isVoidPointerType())
    return false;

  // Use the placement argument before the implicit conversion to void*, so
  // inner origins are still available.
  const Expr *PlacementArg = NE->getPlacementArg(0);
  if (const auto *ICE = dyn_cast<ImplicitCastExpr>(PlacementArg);
      ICE && ICE->getCastKind() == CK_BitCast &&
      PlacementArg->getType()->isVoidPointerType())
    PlacementArg = ICE->getSubExpr();
  OriginList *PlacementList = getOriginsList(*PlacementArg);
  // FIXME: General placement arguments need separate handling to overwrite
  // the right origins.

  handleAccess(PlacementArg);

  // The pointer returned by placement new comes from the placement
  // argument.
  if (PlacementList)
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        NewList->getOuterOriginID(), PlacementList->getOuterOriginID(), true));
  return true;
}

void FactsGenerator::VisitCXXNewExpr(const CXXNewExpr *NE) {
  OriginList *NewList = getOriginsList(*NE);
  const Expr *Init = NE->getInitializer();

  bool HandledAsPlacementNew = false;
  if (NE->getNumPlacementArgs() == 1)
    HandledAsPlacementNew = handlePlacementNew(NE, NewList);

  // Treat ordinary new and replaceable global allocation forms as heap
  // allocations.
  const FunctionDecl *OperatorNew = NE->getOperatorNew();
  if (!HandledAsPlacementNew &&
      (NE->getNumPlacementArgs() == 0 ||
       (OperatorNew && OperatorNew->isReplaceableGlobalAllocationFunction()))) {
    const Loan *L = createLoan(FactMgr, NE);
    CurrentBlockFacts.push_back(
        FactMgr.createFact<IssueFact>(L->getID(), NewList->getOuterOriginID()));
  }

  NewList = NewList->peelOuterOrigin();

  if (!NewList || !Init)
    return;

  // FIXME: OriginList is null for `new[]` initializers. Remove this `Init`
  // check once array origins are supported.
  if (OriginList *InitList = getOriginsList(*Init); InitList)
    flow(NewList, InitList, true);
}

// TODO: An escape fact may fit `throw` and asm better than a use.
void FactsGenerator::VisitCXXThrowExpr(const CXXThrowExpr *TE) {
  if (const Expr *Sub = TE->getSubExpr())
    handleUse(Sub);
}

void FactsGenerator::VisitGCCAsmStmt(const GCCAsmStmt *AS) {
  for (const Expr *Input : AS->inputs())
    handleUse(Input);
  for (unsigned I = 0, N = AS->getNumOutputs(); I != N; ++I)
    if (AS->isOutputPlusConstraint(I)) // Also read.
      handleUse(AS->getOutputExpr(I));
    else
      handleAccess(AS->getOutputExpr(I));
}

void FactsGenerator::VisitCXXTypeidExpr(const CXXTypeidExpr *TE) {
  if (TE->isPotentiallyEvaluated())
    handleAccess(TE->getExprOperand());
}

void FactsGenerator::VisitCXXDeleteExpr(const CXXDeleteExpr *DE) {
  // The destructor may dereference to any depth.
  handleUse(DE->getArgument());
  OriginList *List = getOriginsList(*DE->getArgument());
  CurrentBlockFacts.push_back(
      FactMgr.createFact<InvalidateOriginFact>(List->getOuterOriginID(), DE));
}

// -fbounds-safety conversions between bounds representations keep the
// pointer value, so each passes its operand's origins through. (Opaque
// values, materialized sequences and bounds checks are not CFG statements;
// OriginManager looks through them.)
void FactsGenerator::flowThrough(const Expr *E, const Expr *Sub) {
  if (!Sub)
    return;
  OriginList *Dst = getOriginsList(*E);
  OriginList *Src = getOriginsList(*Sub);
  if (Dst && Src && Dst->getLength() == Src->getLength())
    flow(Dst, Src, /*Kill=*/true);
}

void FactsGenerator::VisitBoundsSafetyPointerPromotionExpr(
    const BoundsSafetyPointerPromotionExpr *PPE) {
  flowThrough(PPE, PPE->getPointer());
}

void FactsGenerator::VisitTerminatedByToIndexableExpr(
    const TerminatedByToIndexableExpr *E) {
  flowThrough(E, E->getPointer());
}

void FactsGenerator::VisitTerminatedByFromIndexableExpr(
    const TerminatedByFromIndexableExpr *E) {
  flowThrough(E, E->getPointer());
}

void FactsGenerator::VisitStmtExpr(const StmtExpr *SE) {
  // A statement expression (`({ ...; e; })`) yields the value of its final
  // expression `e`. Flow `e`'s origins into the statement expression's origin
  // so a borrow `e` carries reaches the value's users.
  const auto *CS = SE->getSubStmt();
  if (!CS || CS->body_empty())
    return;
  const auto *Last = dyn_cast<Expr>(CS->body_back());
  if (!Last)
    return;
  if (OriginList *Dst = getOriginsList(*SE))
    if (OriginList *Src = readValue(Last))
      flow(Dst, Src, /*Kill=*/true);
}

bool FactsGenerator::escapesViaReturn(OriginID OID) const {
  return llvm::any_of(EscapesInCurrentBlock, [OID](const Fact *F) {
    if (const auto *EF = F->getAs<ReturnEscapeFact>())
      return EF->getEscapedOriginID() == OID;
    return false;
  });
}

// Whether destroying an object of type Ty may read the borrows it holds: a
// non-trivial destructor other than an owner's, or (Safe C++) a container or
// smart pointer of views or __unsafe class objects whose destructor does
// something (std::lock_guard unlocks its mutex), which runs theirs (one with
// a trivial destructor reads nothing).
bool FactsGenerator::destructorMayUseBorrows(QualType Ty) const {
  QualType Base = AC.getASTContext().getBaseElementType(Ty);
  QualType Elem = getSafeCXXContainedView(Base);
  // A user [[gsl::Owner]] template (MyVec<T>) destroys its elements like a
  // std container: an __unsafe element type with a destructor may read what
  // it borrows.
  auto UserOwnerOfTrusted = [&] {
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        Base->getAsCXXRecordDecl());
    if (!CTSD || isInStlNamespace(CTSD))
      return false;
    return llvm::any_of(CTSD->getTemplateArgs().asArray(),
                        [](const TemplateArgument &A) {
                          return A.getKind() == TemplateArgument::Type &&
                                 isSafeCXXTrustedClass(
                                     A.getAsType()->getAsCXXRecordDecl()) &&
                                 A.getAsType().isDestructedType() !=
                                     QualType::DK_none;
                        });
  };
  // An owner with lifetime parameters (safe::guard) also borrows what its
  // parameters name, and its destructor may use that borrow (the guard
  // unlocks its guarded), as std::unique_lock's does.
  const auto *BaseRD = Base->getAsCXXRecordDecl();
  return LSOpts.CheckDestructorUses &&
         Ty.isDestructedType() == QualType::DK_cxx_destructor &&
         (!isGslOwnerType(Base) || (BaseRD && getLifetimeParams(BaseRD)) ||
          (!Elem.isNull() && Elem.isDestructedType() != QualType::DK_none) ||
          // A std::pmr container frees its memory through its resource.
          isSafeCXXAllocatorView(Elem) ||
          UserOwnerOfTrusted());
}

void FactsGenerator::handleLifetimeEnds(const CFGLifetimeEnds &LifetimeEnds) {
  const VarDecl *LifetimeEndsVD = LifetimeEnds.getVarDecl();
  if (!LifetimeEndsVD)
    return;
  SourceLocation EndLoc = LifetimeEnds.getTriggerStmt()->getEndLoc();
  // A cleanup callback or a non-trivial destructor (other than an owner's) run
  // at scope exit may read the borrows the variable holds.
  bool HasCleanup = LifetimeEndsVD->hasAttr<CleanupAttr>();
  if (HasCleanup || destructorMayUseBorrows(LifetimeEndsVD->getType()))
    if (OriginList *List = getOriginsList(*LifetimeEndsVD))
      CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(
          UseSite::scopeExit(EndLoc, *LifetimeEndsVD,
                             HasCleanup ? UseKind::Cleanup
                                        : UseKind::Destructor),
          List));
  // A temporary bound to a reference (const Tag& t = Tag(x)) is destroyed
  // here too, not at the end of its full-expression: its destructor uses
  // what the object borrows, as a named variable's does.
  auto Extended = ExtendedTemporaries.find(LifetimeEndsVD);
  if (Extended != ExtendedTemporaries.end())
    for (const MaterializeTemporaryExpr *MTE : Extended->second)
      if (destructorMayUseBorrows(MTE->getType()))
        if (OriginList *List = getOriginsList(*MTE))
          if (OriginList *Object = List->peelOuterOrigin())
            CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(
                UseSite::scopeExit(EndLoc, *LifetimeEndsVD,
                                   UseKind::Destructor),
                Object));
  invalidateAtTrustedDestructor(LifetimeEndsVD, EndLoc);
  if (Extended != ExtendedTemporaries.end())
    for (const MaterializeTemporaryExpr *MTE : Extended->second)
      if (OriginList *List = getOriginsList(*MTE))
        invalidateAtTrustedDestructor(MTE->getType(), List->peelOuterOrigin(),
                                      MTE);
  // Expire the origin when its variable's lifetime ends to ensure liveness
  // doesn't persist through loop back-edges.
  std::optional<OriginID> ExpiredOID;
  if (OriginList *List = getOriginsList(*LifetimeEndsVD)) {
    OriginID OID = List->getOuterOriginID();
    // Skip origins that escape via return; the escape checker needs their loans
    // to remain until the return statement is processed.
    if (!escapesViaReturn(OID))
      ExpiredOID = OID;
  }
  CurrentBlockFacts.push_back(FactMgr.createFact<ExpireFact>(
      AccessPath(LifetimeEndsVD), EndLoc, ExpiredOID));
  if (Extended != ExtendedTemporaries.end())
    for (const MaterializeTemporaryExpr *MTE : Extended->second)
      CurrentBlockFacts.push_back(
          FactMgr.createFact<ExpireFact>(AccessPath(MTE), EndLoc));
}

// A temporary is destroyed at the end of its full-expression, after the rest
// of it ran ((Tag(*u), u.reset(), 0)): its destructor uses what it borrows
// there.
void FactsGenerator::handleTemporaryDtor(const CFGTemporaryDtor &Dtor) {
  const CXXBindTemporaryExpr *BTE = Dtor.getBindTemporaryExpr();
  if (!BTE)
    return;
  if (destructorMayUseBorrows(BTE->getType())) {
    if (OriginList *List = getOriginsList(*BTE))
      CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(*BTE, List));
    if (auto It = ChangedTemporaries.find(BTE); It != ChangedTemporaries.end())
      if (OriginList *List = getOriginsList(*It->second))
        if (OriginList *Object = List->peelOuterOrigin())
          CurrentBlockFacts.push_back(
              FactMgr.createFact<UseFact>(*It->second, Object));
  }
  invalidateAtTrustedDestructor(BTE->getType(), getOriginsList(*BTE), BTE);
  if (auto It = ExpireAtDtor.find(BTE); It != ExpireAtDtor.end())
    CurrentBlockFacts.push_back(FactMgr.createFact<ExpireFact>(
        AccessPath(It->second.first), It->second.second));
}

void FactsGenerator::handleFullExprCleanup(
    const CFGFullExprCleanup &FullExprCleanup,
    const llvm::SmallPtrSetImpl<const CXXBindTemporaryExpr *> &LaterDtors) {
  for (const auto *MTE : FullExprCleanup.getExpiringMTEs()) {
    if (const CXXBindTemporaryExpr *BTE = getBoundTemporary(MTE->getSubExpr());
        BTE && LaterDtors.contains(BTE)) {
      ExpireAtDtor[BTE] = {MTE, FullExprCleanup.getCleanupLoc()};
      continue;
    }
    CurrentBlockFacts.push_back(FactMgr.createFact<ExpireFact>(
        AccessPath(MTE), FullExprCleanup.getCleanupLoc()));
  }
}

void FactsGenerator::handleExitBlock() {
  bool IsDestructor = isa_and_nonnull<CXXDestructorDecl>(AC.getDecl());
  for (const Origin &O : FactMgr.getOriginMgr().getOrigins())
    // Create FieldEscapeFacts for all field origins that remain live at exit.
    // Fields in destructors do not escape since the object is being destroyed.
    if (auto *FD = dyn_cast_if_present<FieldDecl>(O.getDecl());
        FD && !IsDestructor)
      EscapesInCurrentBlock.push_back(
          FactMgr.createFact<FieldEscapeFact>(O.ID, FD));
    else if (auto *VD = dyn_cast_if_present<VarDecl>(O.getDecl())) {
      // Create GlobalEscapeFacts for all origins with global-storage that
      // remain live at exit.
      if (VD->hasGlobalStorage()) {
        EscapesInCurrentBlock.push_back(
            FactMgr.createFact<GlobalEscapeFact>(O.ID, VD));
      }
    }

  // Keep the never-expiring `this` origin live at exit: the object outlives
  // the method, so whatever it holds (e.g. borrows captured via
  // [[clang::lifetime_capture_by_this]], or loans reachable through its
  // fields) is considered used after the method returns. This is emitted for
  // every method with a `this` origin, not only those that capture something.
  // Destructors are skipped since the object is being destroyed.
  if (auto ThisOrigins = FactMgr.getOriginMgr().getThisOrigins();
      ThisOrigins && !IsDestructor) {
    EscapesInCurrentBlock.push_back(FactMgr.createFact<ThisEscapeFact>(
        (*ThisOrigins)->getOuterOriginID(), AC.getDecl()->getEndLoc()));
    // Safe C++: what an __unsafe class object was given here (std::swap(
    // *this, t), Init(s)) is still held when the caller next uses it.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(AC.getDecl());
        MD &&
        (isSafeCXXTrustedClass(MD->getParent()) || BaseOrDelegatingEscape))
      for (OriginList *L = (*ThisOrigins)->peelOuterOrigin(); L;
           L = L->peelOuterOrigin())
        EscapesInCurrentBlock.push_back(FactMgr.createFact<ThisEscapeFact>(
            L->getOuterOriginID(), AC.getDecl()->getEndLoc()));
  }

  // Storage reachable through a reference parameter, i.e. every origin of the
  // parameter but the outermost, is visible to the caller. A pointer parameter
  // can be pointed at local storage, so stores through it are not necessarily
  // visible to the caller.
  if (const auto *Fn = dyn_cast_if_present<FunctionDecl>(AC.getDecl()))
    for (const ParmVarDecl *PVD : Fn->parameters()) {
      OriginList *List = getOriginsList(*PVD);
      if (!List)
        continue;
      // Safe C++: a caller takes what a pointer or a view parameter points at
      // to borrow from the call's other arguments only
      // (handleSafeCXXOutParamFlow), so storing a borrow of a local there is
      // an escape, as through a reference (a pointer pointed at a local
      // instead is refused too: sound, not precise).
      QualType PT = PVD->getType();
      if (!PT->isReferenceType()) {
        if (!AC.getASTContext().getLangOpts().SafeCXX ||
            !(PT->isPointerType() || isPointerLikeType(PT)))
          continue;
      }
      for (OriginList *Inner = List->peelOuterOrigin(); Inner;
           Inner = Inner->peelOuterOrigin())
        EscapesInCurrentBlock.push_back(FactMgr.createFact<ParamEscapeFact>(
            Inner->getOuterOriginID(), PVD));
    }
}

// Safe C++: whether Ctor builds a standard lock (lock_guard, scoped_lock,
// unique_lock, shared_lock) and Arg is a standard mutex.
static bool isStdLockOfMutex(const CXXConstructorDecl *Ctor, QualType Arg) {
  auto Named = [](const CXXRecordDecl *RD, std::initializer_list<StringRef> N) {
    return RD && isInStlNamespace(RD) && RD->getIdentifier() &&
           llvm::is_contained(N, RD->getName());
  };
  return Named(Ctor->getParent(),
               {"lock_guard", "scoped_lock", "unique_lock", "shared_lock"}) &&
         Named(Arg.getNonReferenceType()->getAsCXXRecordDecl(),
               {"mutex", "recursive_mutex", "timed_mutex",
                "recursive_timed_mutex", "shared_mutex", "shared_timed_mutex"});
}

void FactsGenerator::handleGSLPointerConstruction(const CXXConstructExpr *CCE) {
  assert(isGslPointerType(CCE->getType()));
  // Only lifetimebound parameters propagate for a constructor taking several
  // arguments; the owner heuristic applies to single-argument construction.
  if (CCE->getNumArgs() != 1) {
    handleFunctionCall(CCE, /*IsGslConstruction=*/true);
    return;
  }
  // Safe C++: a view class built from another view (other than a copy of its
  // own kind) may point deeper into it, so it takes the general path.
  if (AC.getASTContext().getLangOpts().SafeCXX &&
      (isSafeCXXViewClass(CCE->getConstructor()->getParent()) ||
       isSafeCXXTrustedClass(CCE->getConstructor()->getParent())) &&
      !CCE->getConstructor()->isCopyOrMoveConstructor()) {
    handleFunctionCall(CCE, /*IsGslConstruction=*/true);
    return;
  }

  const Expr *Arg = CCE->getArg(0);
  if (isGslPointerType(Arg->getType())) {
    // GSL pointer is constructed from another gsl pointer.
    // Example:
    //  View(View v);
    //  View(const View &v);
    OriginList *ArgList = readValue(Arg);
    assert(ArgList && "GSL pointer argument should have an origin list");
    flow(getOriginsList(*CCE), ArgList, /*Kill=*/true);
  } else if (Arg->getType()->isPointerType()) {
    // GSL pointer is constructed from a raw pointer. Flow only the outermost
    // raw pointer. Example:
    //  View(const char*);
    //  Span<int*>(const in**);
    OriginList *ArgList = getOriginsList(*Arg);
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        getOriginsList(*CCE)->getOuterOriginID(), ArgList->getOuterOriginID(),
        /*Kill=*/true));
  } else {
    // This could be a new borrow.
    // TODO: Add code example here.
    handleFunctionCall(CCE, /*IsGslConstruction=*/true);
  }
}

void FactsGenerator::handleMovedArgsInCall(const FunctionDecl *FD,
                                           ArrayRef<const Expr *> Args) {
  // std::unique_ptr::release() transfers ownership.
  // Treat it as a move to prevent false-positive warnings when the unique_ptr
  // destructor runs after ownership has been transferred.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      MD && hasImplicitObjectArg(*FD) && isUniquePtrRelease(*MD)) {
    const Expr *UniquePtrExpr = Args[0];
    OriginList *MovedOrigins = getOriginsList(*UniquePtrExpr);
    if (MovedOrigins)
      CurrentBlockFacts.push_back(FactMgr.createFact<MovedOriginFact>(
          UniquePtrExpr, MovedOrigins->getOuterOriginID()));
  }

  for (unsigned I = 0; I < Args.size(); ++I) {
    // Null for the implicit 'this' arg, which cannot be moved.
    const ParmVarDecl *PVD = getParamForArg(*FD, I);
    if (!PVD)
      continue;
    // In principle, explicit object parameters can be moved, but skip marking
    // them as moved for consistency with implicit 'this'.
    if (PVD->isExplicitObjectParameter())
      continue;
    if (!PVD->getType()->isRValueReferenceType())
      continue;
    // Skip lifetime annotated r-value reference parameters. Lifetime annotation
    // indicates that the parameter is borrowed (not consumed), so it should not
    // be marked as moved even though it's an r-value reference.
    if (PVD->hasAttr<LifetimeBoundAttr>() ||
        PVD->hasAttr<LifetimeCaptureByAttr>())
      continue;
    const Expr *Arg = Args[I];
    OriginList *MovedOrigins = getOriginsList(*Arg);
    assert(MovedOrigins->getLength() >= 1 &&
           "unexpected length for r-value reference param");
    // Arg is being moved to this parameter. Mark the origin as moved.
    CurrentBlockFacts.push_back(FactMgr.createFact<MovedOriginFact>(
        Arg, MovedOrigins->getOuterOriginID()));
  }
}

// optional<string_view>(s), o = s, o.emplace(s): the library forwards s by
// non-const reference, but only to build a std view of it, which reads it.
// (A view class's constructor is user code and may take it to change it.)
static bool buildsStdViewElement(const Expr *Call, const FunctionDecl *FD,
                                 ArrayRef<const Expr *> Args, unsigned I) {
  if (!isInStlNamespace(FD) || !FD->getPrimaryTemplate() ||
      !getSafeCXXContainedView(Args[I]->getType()).isNull())
    return false;
  QualType E = getSafeCXXContainedView(Call->getType());
  if (E.isNull() && hasImplicitObjectArg(*FD) && !Args.empty())
    E = getSafeCXXContainedView(Args[0]->getType());
  const auto *RD = E.isNull() ? nullptr : E->getAsCXXRecordDecl();
  return RD && isInStlNamespace(RD);
}

// Where argument I of a library call that forwards a pack to a constructor
// (emplace, make_unique, optional(in_place, ...)) lands: as the K-th of N
// constructor arguments. libc++ takes std::in_place as a template parameter
// too; a tag (an empty std class) is not handed to the constructor.
static void forwardedPosition(const FunctionDecl &FD,
                              ArrayRef<const Expr *> Args, unsigned I,
                              unsigned &K, unsigned &N) {
  auto IsTag = [](const Expr *A) {
    const auto *RD = A->getType().getNonReferenceType()->getAsCXXRecordDecl();
    return RD && isInStlNamespace(RD) && RD->hasDefinition() && RD->isEmpty();
  };
  K = N = 0;
  for (unsigned J = 0; J < Args.size(); ++J)
    if (isForwardingParam(FD, getParamForArg(FD, J)) && !IsTag(Args[J])) {
      K += J < I;
      ++N;
    }
}

void FactsGenerator::handleInvalidatingCall(const Expr *Call,
                                            const FunctionDecl *FD,
                                            ArrayRef<const Expr *> Args) {
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (AC.getASTContext().getLangOpts().SafeCXX) {
    // Safe C++ is sound rather than precise: anything that can modify an
    // object invalidates every borrow into it. That is a non-const method
    // (other than an element accessor) or a non-const reference or pointer
    // parameter, whatever the callee actually does.
    auto Invalidate = [&](const Expr *Arg, bool KeepsElementReferences = false,
                          bool ViewClassObject = false) {
      if (OriginList *L = getOriginsList(*Arg)) {
        std::optional<OriginID> Targets;
        if (ViewClassObject && Arg->isGLValue())
          if (OriginList *In = L->peelOuterOrigin())
            Targets = In->getOuterOriginID();
        CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
            L->getOuterOriginID(), Call, /*InteriorOnly=*/true,
            KeepsElementReferences, Targets));
      }
    };
    // A std::pmr arena's release() frees all it handed out: every borrow of
    // the arena ends (a container built on it holds &arena), not only borrows
    // into it (safe-c-lean SafeCxx/Pmr.lean, Op.release).
    if (MD && hasImplicitObjectArg(*MD) && !Args.empty() && MD->getIdentifier() &&
        MD->getName() == "release" && isInStlNamespace(MD->getParent()) &&
        MD->getParent()->getIdentifier() &&
        (MD->getParent()->getName() == "monotonic_buffer_resource" ||
         MD->getParent()->getName() == "unsynchronized_pool_resource" ||
         MD->getParent()->getName() == "synchronized_pool_resource"))
      if (OriginList *L = getOriginsList(*Args[0]))
        CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
            L->getOuterOriginID(), Call, /*InteriorOnly=*/false));
    if (MD && hasImplicitObjectArg(*MD) && !Args.empty() && !MD->isConst() &&
        !isSafeCXXElementAccessor(*MD) && !RangeForAccessorCalls.contains(Call))
      Invalidate(Args[0], keepsSafeCXXElementReferences(*MD),
                 isSafeCXXViewClass(MD->getParent()));
    // A view class's methods, const or not, can write through the
    // references it holds.
    bool Closure = MD && hasImplicitObjectArg(*MD) && !Args.empty() &&
                   isSafeCXXBorrowingClosure(MD->getParent());
    bool ViewObject = MD && hasImplicitObjectArg(*MD) && !Args.empty() &&
                      isSafeCXXViewClass(MD->getParent());
    // An __unsafe class's non-const members may write through what the
    // object borrows; its const members are trusted to change nothing.
    bool TrustedWrite = MD && hasImplicitObjectArg(*MD) && !Args.empty() &&
                        isSafeCXXTrustedClass(MD->getParent()) &&
                        !MD->isConst();
    // A view or iterator that can write (span<T>, iterator), passed by value
    // or by any reference, lets the callee change what it points into, and
    // that can free what is inside the elements (vv[0][0] after a callee or
    // algorithm assigns vv[0]). const on the view itself does not stop it.
    auto InvalidateTarget = [&](const Expr *Arg) {
      if (OriginList *L = getOriginsList(*Arg)) {
        if (Arg->isGLValue() &&
            (isPointerLikeType(Arg->getType()) ||
             isSafeCXXBorrowingClosure(Arg->getType()->getAsCXXRecordDecl())))
          L = L->peelOuterOrigin();
        if (L)
          CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
              L->getOuterOriginID(), Call, /*InteriorOnly=*/true));
      }
    };
    // Through o->grow() or it->grow() the object is a pointer to the view
    // (operator-> or a raw array iterator): the view's own origin is one level
    // in, as it is for (*o).grow().
    QualType ObjT = Args.empty() ? QualType() : Args[0]->getType();
    bool ObjPtr = !ObjT.isNull() && ObjT->isPointerType();
    if ((ViewObject &&
         !isSafeCXXReadOnlyView(ObjPtr ? ObjT->getPointeeType() : ObjT)) ||
        Closure || TrustedWrite) {
      if (ObjPtr && !Args[0]->isGLValue()) {
        if (OriginList *L = getOriginsList(*Args[0]))
          if ((L = L->peelOuterOrigin()))
            CurrentBlockFacts.push_back(
                FactMgr.createFact<InvalidateOriginFact>(
                    L->getOuterOriginID(), Call, /*InteriorOnly=*/true));
      } else
        InvalidateTarget(Args[0]);
    }
    // The library destroys, copies, moves and assigns the elements it holds
    // or is given (clear, reset, o = nullopt, reallocation, a copy of the
    // container, push_back(t)). For an __unsafe class that runs its own code,
    // which may change what each element borrows, as a non-const call on
    // each element would. Only members that hand out elements or read run
    // none. (A swap of two containers' buffers runs none either, but is
    // taken as running them: no program needed that exemption.)
    if (isInStlNamespace(FD)) {
      bool ObjectArg = hasImplicitObjectArg(*FD);
      bool Keeps = false;
      if (MD && ObjectArg)
        Keeps = MD->isConst() || isSafeCXXElementAccessor(*MD) ||
                RangeForAccessorCalls.contains(Call);
      for (unsigned I = 0; I < Args.size(); ++I) {
        if (I == 0 && ObjectArg && Keeps)
          continue;
        QualType T = Args[I]->getType();
        bool Ptr = I == 0 && ObjectArg && T->isPointerType();
        if (!mayRunTrustedSpecialMembers(Ptr ? T->getPointeeType() : T))
          continue;
        // A method of an internal base (optional::reset) gets the object
        // through a cast whose origins are a copy: invalidate the object's.
        const Expr *A = Args[I];
        while (const auto *ICE = dyn_cast<ImplicitCastExpr>(A)) {
          CastKind K = ICE->getCastKind();
          if (K != CK_DerivedToBase && K != CK_UncheckedDerivedToBase &&
              K != CK_NoOp)
            break;
          A = ICE->getSubExpr();
        }
        // The object itself too: a mutable field may change.
        OriginList *L = getOriginsList(*A);
        for (; L; L = L->peelOuterOrigin())
          CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
              L->getOuterOriginID(), Call, /*InteriorOnly=*/true));
      }
    }
    // std::begin(v) is v.begin(): it takes v by non-const reference only to
    // hand back a mutable iterator; std::as_const(v) only adds const.
    if (!MD && isInStlNamespace(FD) && FD->getIdentifier() &&
        llvm::is_contained({"begin", "end", "rbegin", "rend", "cbegin", "cend",
                            "crbegin", "crend", "size", "ssize", "empty",
                            "as_const"},
                           FD->getName()))
      return;
    for (unsigned I = 0; I < Args.size(); ++I) {
      const ParmVarDecl *PVD = getParamForArg(*FD, I);
      if (!PVD)
        continue;
      QualType T = PVD->getType();
      QualType Target = T->isReferenceType() ? T.getNonReferenceType() : T;
      // A container of views, a span of them or an iterator into one hands
      // the callee every element, and a copy of an element can write through
      // what it borrows (a const one too: a view's constness is shallow). The
      // elements' borrows are the innermost origin, as for v[i] = t.
      if (QualType E = getSafeCXXViewSource(Target);
          !E.isNull() && !isSafeCXXReadOnlyView(E) && mayWriteThroughViews(FD))
        if (OriginList *L = getOriginsList(*Args[I])) {
          while (OriginList *In = L->peelOuterOrigin())
            L = In;
          CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
              L->getOuterOriginID(), Call, /*InteriorOnly=*/true));
        }
      // A named lambda handed to an algorithm: each call can write through
      // its captures.
      if (isSafeCXXBorrowingClosure(Target->getAsCXXRecordDecl())) {
        const auto *LE = dyn_cast<LambdaExpr>(Args[I]->IgnoreImplicit());
        if (!LE)
          InvalidateTarget(Args[I]);
        // One given straight to an algorithm changes only what it captures
        // by non-const reference (addAlgorithmCaptures).
        else if (changesCaptures(LE)) {
          auto Init = LE->capture_init_begin();
          for (const LambdaCapture &C : LE->captures()) {
            const Expr *E = *Init++;
            if (E && isChangingCapture(C))
              Invalidate(E);
          }
        }
      } else if ((isPointerLikeType(Target) || isLibraryIteratorType(Target)) &&
                 !isSafeCXXReadOnlyView(Target)) {
        StringRef Alg = libraryAlgorithmName(FD);
        bool Reads =
            !Alg.empty() &&
            getLibraryParamRoles(FD)[PVD->getFunctionScopeIndex()].Role !=
                LibraryParamRole::Output &&
            !algorithmWritesInputs(FD, Args);
        if (mayWriteThroughViews(FD) && !Reads)
          InvalidateTarget(Args[I]);
        // An __unsafe class object taken by non-const reference can be
        // changed itself, not only written through.
        if (T->isReferenceType() && !Target.isConstQualified() &&
            isSafeCXXTrustedClass(Target->getAsCXXRecordDecl()))
          Invalidate(Args[I]);
      } else if (T->isPointerType() && isPointerLikeType(T->getPointeeType()) &&
                 !isSafeCXXReadOnlyView(T->getPointeeType())) {
        // f(this) in a view class's method, even to a const pointer: the
        // view is one level in, as for o->grow().
        if (OriginList *L = getOriginsList(*Args[I]))
          if ((L = Args[I]->isGLValue() ? L->peelOuterOrigin() : L))
            if ((L = L->peelOuterOrigin()))
              CurrentBlockFacts.push_back(
                  FactMgr.createFact<InvalidateOriginFact>(
                      L->getOuterOriginID(), Call, /*InteriorOnly=*/true));
      } else if ((T->isReferenceType() || T->isPointerType()) &&
                 !T->getPointeeType().isConstQualified() &&
                 !isSafeCXXReadOnlyFormatArg(*FD, *PVD) &&
                 !buildsStdViewElement(Call, FD, Args, I) &&
                 !buildsSpanOfContainer(FD, Args, I))
        Invalidate(Args[I]);
      else if (!T->isReferenceType() && !T->isPointerType() &&
               getSafeCXXBorrowShape(Target) == SafeCXXBorrowShape::Unknown &&
               mayWriteThroughViews(FD))
        // A value holding borrows in no shape above: the callee may write
        // through any of them.
        InvalidateTarget(Args[I]);
    }
    return;
  }
  if (!MD || !MD->isInstance())
    return;

  if (!isInvalidationMethod(*MD))
    return;

  // Heuristics to turn-down false positives. Skip member field expressions for
  // now. This is not a perfect filter and will still surface some false
  // positives (e.g. `auto& r = s.v`). Static data members are not fields.
  const Expr *Obj = ignoreParensAndImpCasts(Args[0]);
  if (const auto *ME = dyn_cast<MemberExpr>(Obj);
      !isa<DeclRefExpr>(Obj) && !(ME && isa<VarDecl>(ME->getMemberDecl())))
    return;

  OriginList *ThisList = getOriginsList(*Args[0]);
  if (ThisList)
    CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
        ThisList->getOuterOriginID(), Call));
}

void FactsGenerator::handleDestructiveCall(const Expr *Call,
                                           const FunctionDecl *FD,
                                           ArrayRef<const Expr *> Args) {
  if (!destructsFirstArg(*FD))
    return;
  OriginList *ArgList = getOriginsList(*Args[0]);
  if (ArgList)
    CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
        ArgList->getOuterOriginID(), Call));
}

void FactsGenerator::handleImplicitObjectFieldUses(const Expr *Call,
                                                   const FunctionDecl *FD) {
  const auto *MemberCall = dyn_cast_or_null<CXXMemberCallExpr>(Call);
  if (!MemberCall)
    return;

  if (!isa_and_present<CXXThisExpr>(
          ignoreParensAndImpCasts(MemberCall->getImplicitObjectArgument())))
    return;

  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  assert(MD && "Function must be a CXXMethodDecl for member calls");

  const auto *ClassDecl = MD->getParent()->getDefinition();
  if (!ClassDecl)
    return;

  // Walking the fields visits every member declaration of the class and its
  // bases, so do it once per class.
  auto [It, Inserted] = ImplicitObjectFieldLists.try_emplace(ClassDecl);
  llvm::SmallVectorImpl<OriginList *> &FieldLists = It->second;
  if (Inserted) {
    const auto CollectFields = [&](const CXXRecordDecl *RD) {
      for (const auto *Field : RD->fields())
        if (auto *FieldList = getOriginsList(*Field))
          FieldLists.push_back(FieldList);
    };
    CollectFields(ClassDecl);
    ClassDecl->forallBases([&](const CXXRecordDecl *Base) {
      CollectFields(Base);
      return true;
    });
  }

  for (OriginList *FieldList : FieldLists)
    CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(*Call, FieldList));
}

void FactsGenerator::handleLifetimeCaptureBy(const FunctionDecl *FD,
                                             ArrayRef<const Expr *> Args) {
  if (Args.empty())
    return;
  // FIXME: Add support for capture_by on constructors.
  if (isa<CXXConstructorDecl>(FD))
    return;
  auto getArgCaptureByAttr =
      [FD](unsigned I) -> std::pair<const LifetimeCaptureByAttr *, QualType> {
    if (I == 0 && hasImplicitObjectArg(*FD))
      return {getCaptureByAttrFromFunctionType(FD),
              cast<CXXMethodDecl>(FD)->getFunctionObjectParameterType()};
    if (const ParmVarDecl *PVD = getParamForArg(*FD, I))
      return {PVD->getAttr<LifetimeCaptureByAttr>(), PVD->getType()};
    return {nullptr, QualType()};
  };
  for (unsigned I = 0; I < Args.size(); ++I) {
    auto [Attr, ParamType] = getArgCaptureByAttr(I);
    if (!Attr)
      continue;
    OriginList *CapturedOriginList = getOriginsList(*Args[I]);
    if (!CapturedOriginList)
      continue;
    // For references to pointer-like types, peel the outer origin (the pointer
    // object itself) so that we capture the underlying data (the inner origin).
    if (!ParamType.isNull() &&
        (ParamType->isReferenceType() &&
         isPointerLikeType(ParamType->getPointeeType())) &&
        CapturedOriginList->getLength() > 1)
      CapturedOriginList = CapturedOriginList->peelOuterOrigin();
    for (int CapturingArgIdx : Attr->params()) {
      // FIXME: Add support for capturing to Global/unknown.
      if (CapturingArgIdx == LifetimeCaptureByAttr::Global ||
          CapturingArgIdx == LifetimeCaptureByAttr::Unknown ||
          CapturingArgIdx == LifetimeCaptureByAttr::Invalid)
        continue;
      // FIXME: Diagnose bad CapturingArgIdx.
      if (CapturingArgIdx != LifetimeCaptureByAttr::This &&
          (CapturingArgIdx < 0 ||
           static_cast<size_t>(CapturingArgIdx) >= Args.size()))
        continue;
      const Expr *CapturedByArg = Args[CapturingArgIdx];
      assert(CapturedByArg && "Capturer expression must be valid");

      OriginList *Dest = readValue(CapturedByArg);
      if (!Dest)
        continue;
      // KillDest=false because we cannot know if previous captures are being
      // replaced or accumulated. Multiple successive captures into the same
      // destination must all be tracked, so captured lifetimes are always
      // merged.
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dest->getOuterOriginID(), CapturedOriginList->getOuterOriginID(),
          /*KillDest=*/false));
    }
  }
}

void FactsGenerator::handleSafeCXXOutParamFlow(const FunctionDecl *FD,
                                               ArrayRef<const Expr *> Args) {
  if (Args.empty())
    return;
  // The library's own calls (push_back, swap, emplace) say exactly what
  // enters which container (handleSafeCXXViewContainerCall), but only for a
  // container named as an object: through a pointer (out->push_back(t) on a
  // pointer parameter) they take the default below.
  bool Library = isInStlNamespace(FD);
  auto ThroughPointer = [&](const Expr *A) {
    const auto *UO =
        dyn_cast<UnaryOperator>(A->IgnoreParenNoopCasts(AC.getASTContext()));
    return A->getType()->isPointerType() || (UO && UO->getOpcode() == UO_Deref);
  };
  if (Library && !(hasImplicitObjectArg(*FD) && ThroughPointer(Args[0])))
    return;
  // A body this checker does not see (a declaration, an __unsafe function)
  // is trusted to keep to its [[clang::lifetime_capture_by]] attributes when
  // it has any (MayFlow). A checked body is not held to them, so its calls
  // take the default. (The same split as for returns: a declaration's
  // lifetimebound is trusted.)
  const FunctionDecl *Def = FD->getDefinition();
  bool Checked = !Library && Def && Def->doesThisDeclarationHaveABody() &&
                 !isSafeCXXUnsafeDecl(Def) &&
                 !AC.getASTContext().getSourceManager().isInSystemHeader(
                     Def->getLocation());
  bool ObjectArg = hasImplicitObjectArg(*FD);
  auto CaptureByOf = [&](unsigned J) -> const LifetimeCaptureByAttr * {
    if (J == 0 && ObjectArg)
      return getCaptureByAttrFromFunctionType(FD);
    const ParmVarDecl *P = getParamForArg(*FD, J);
    return P ? P->getAttr<LifetimeCaptureByAttr>() : nullptr;
  };
  bool Narrow = false;
  if (!Checked && !Library)
    for (unsigned J = 0; J < Args.size(); ++J)
      Narrow |= CaptureByOf(J) != nullptr;
  // With the attributes, argument J goes only where its own names (an
  // argument index, or `this` for the object).
  auto MayFlow = [&](unsigned J, unsigned I) {
    // A checked body may store into a parameter that another one names in
    // [[clang::lifetime_capture_by]] only what names it (the checker holds
    // it to that: Rust's `'s: 'out`), so only those arguments flow there.
    if (!Narrow && Checked && !isa<CXXConstructorDecl>(Def))
      if (const ParmVarDecl *To = getParamForArg(*Def, I);
          To && isSafeCXXOutParam(Def, To)) {
        const ParmVarDecl *From = getParamForArg(*Def, J);
        return From && capturesInto(Def, From, To);
      }
    if (!Narrow)
      return true;
    const LifetimeCaptureByAttr *A = CaptureByOf(J);
    return A && llvm::any_of(A->params(), [&](int Idx) {
             return Idx == (int)I ||
                    (Idx == LifetimeCaptureByAttr::This && I == 0 &&
                     ObjectArg) ||
                    // Somewhere not named: anywhere.
                    Idx == LifetimeCaptureByAttr::Global ||
                    Idx == LifetimeCaptureByAttr::Unknown ||
                    Idx == LifetimeCaptureByAttr::Invalid;
           });
  };
  // What a pointer or view expression points at, as origins that outlive the
  // call: a copy of a named pointer (out, a parameter) has origins of its
  // own, and what the callee stores must reach the variable's.
  auto Pointee = [&](const Expr *A) -> OriginList * {
    while (true) {
      A = A->IgnoreParens();
      // Any implicit cast: f(v) makes a span of v by a constructor
      // conversion (Sema allows only such forms, or a parameter).
      if (const auto *ICE = dyn_cast<ImplicitCastExpr>(A)) {
        A = ICE->getSubExpr();
        continue;
      }
      if (const auto *CCE = dyn_cast<CXXConstructExpr>(A);
          CCE && CCE->getNumArgs() == 1 &&
          CCE->getConstructor()->isCopyOrMoveConstructor()) {
        A = CCE->getArg(0);
        continue;
      }
      if (const auto *MTE = dyn_cast<MaterializeTemporaryExpr>(A)) {
        A = MTE->getSubExpr();
        continue;
      }
      if (const auto *FC = dyn_cast<CXXFunctionalCastExpr>(A)) {
        A = FC->getSubExpr();
        continue;
      }
      if (const auto *BTE = dyn_cast<CXXBindTemporaryExpr>(A)) {
        A = BTE->getSubExpr();
        continue;
      }
      break;
    }
    // A view of a container of views (span(v)): the container's elements.
    if (const auto *CCE = dyn_cast<CXXConstructExpr>(A))
      for (const Expr *Arg : CCE->arguments())
        if (Arg->isGLValue() && isSafeCXXViewContainer(Arg->getType()))
          if (OriginList *L = getOriginsList(*Arg))
            return L->peelOuterOrigin();
    OriginList *L = getOriginsList(*A);
    if (L && A->isGLValue())
      L = L->peelOuterOrigin();
    return L ? L->peelOuterOrigin() : nullptr;
  };
  // What an object expression holds; through *p, what p points at.
  auto Held = [&](const Expr *A) -> OriginList * {
    const Expr *S = A->IgnoreParenNoopCasts(AC.getASTContext());
    if (const auto *UO = dyn_cast<UnaryOperator>(S);
        UO && UO->getOpcode() == UO_Deref)
      return Pointee(UO->getSubExpr());
    OriginList *L = getOriginsList(*A);
    return L && A->isGLValue() ? L->peelOuterOrigin() : nullptr;
  };
  // The origins of what argument I lets the callee change: the object a
  // non-const reference or pointer names, or the targets of a view that can
  // write (a span of views by value). Null if the callee cannot store a
  // borrow there.
  auto Writable = [&](unsigned I) -> OriginList * {
    if (!getOriginsList(*Args[I]))
      return nullptr;
    QualType T;
    if (I == 0 && ObjectArg) {
      const auto *MD = cast<CXXMethodDecl>(FD);
      // A class of our own can hold a borrow only as a view class, whose
      // borrows its constructor sets and nothing else changes (Sema), or as
      // an __unsafe class, whose calls handleSafeCXXTrustedCall follows. So
      // only the library's containers, through a pointer, get new borrows.
      if (!Library || MD->isConst() ||
          isa<CXXConstructorDecl, CXXDestructorDecl>(MD))
        return nullptr;
      T = Args[0]->getType();
      if (!T->isPointerType())
        return Held(Args[0]);
    } else {
      const ParmVarDecl *P = getParamForArg(*FD, I);
      if (!P)
        return nullptr;
      T = P->getType();
      if (T->isReferenceType())
        return T.getNonReferenceType().isConstQualified() ? nullptr
                                                          : Held(Args[I]);
    }
    // A pointer, or a view by value: the callee writes what it points at.
    if (!(T->isPointerType() || isPointerLikeType(T)) ||
        (T->isPointerType() && T->getPointeeType().isConstQualified()) ||
        isSafeCXXReadOnlyView(T))
      return nullptr;
    return Pointee(Args[I]);
  };
  for (unsigned I = 0; I < Args.size(); ++I) {
    OriginList *Dst = Writable(I);
    if (!Dst)
      continue;
    // A temporary (push_back(T&&)) is not read after the call, but by its
    // destructor, which may read what it borrows.
    if (isa<MaterializeTemporaryExpr>(Args[I]->IgnoreImpCasts()) &&
        !destructorMayUseBorrows(Args[I]->getType().getNonReferenceType()))
      continue;
    // Every level of every other argument (a reference's own loan too: the
    // callee may keep its address) may land anywhere in what Dst holds, at
    // any depth inside what it borrows. The argument itself is left out:
    // what it already holds stays (KillDest=false), and a borrow of its own
    // inside stored into it is refused in the callee.
    for (unsigned J = 0; J < Args.size(); ++J) {
      if (J == I || !MayFlow(J, I))
        continue;
      // A view or pointer passed by reference lends what it points at, not
      // its own address, as for a returned borrow (checked code cannot take
      // the address; a temporary view would otherwise end too soon).
      OriginList *First = getOriginsList(*Args[J]);
      if (First && Args[J]->isGLValue() &&
          isPointerLikeType(Args[J]->getType()))
        First = First->peelOuterOrigin();
      for (OriginList *Src = First; Src; Src = Src->peelOuterOrigin())
        for (OriginList *D = Dst; D; D = D->peelOuterOrigin())
          CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
              D->getOuterOriginID(), Src->getOuterOriginID(),
              /*KillDest=*/false, /*Interior=*/true, nullptr,
              /*AnyDepth=*/true));
    }
  }
}

void FactsGenerator::handleFreeingCall(const Expr *Call, const FunctionDecl *FD,
                                       ArrayRef<const Expr *> Args) {
  if (!isFreeingFunction(*FD))
    return;
  auto InvalidateArg = [&](unsigned ArgIndex) {
    assert(ArgIndex < Args.size() && "Arg index should be in bounds");

    OriginList *ArgList = getOriginsList(*Args[ArgIndex]);
    if (!ArgList)
      return;
    CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
        ArgList->getOuterOriginID(), Call));
  };

  bool HasOwnershipTakesAttr = false;
  for (const OwnershipAttr *Attr : FD->specific_attrs<OwnershipAttr>()) {
    if (Attr->getOwnKind() != OwnershipAttr::Takes)
      continue;
    HasOwnershipTakesAttr = true;
    for (const ParamIdx &Idx : Attr->args()) {
      // Attribute indices count implicit 'this', but constructor Args omits it:
      // the first explicit parameter (2) maps to Args[0], not Args[1].
      InvalidateArg(Idx.getLLVMIndex() - isa<CXXConstructorDecl>(FD));
    }
  }
  // Allocating/freeing builtins (e.g. `free`, `realloc`) free their first
  // argument.
  if (!HasOwnershipTakesAttr) {
    assert(!Args.empty() && "freeing builtins take at least one argument");
    InvalidateArg(0);
  }
}

void FactsGenerator::handleAllocatingCall(const Expr *Call,
                                          const FunctionDecl *FD) {
  if (!isAllocatingFunction(*FD))
    return;
  const auto *CE = dyn_cast<CallExpr>(Call);
  if (!CE)
    return;
  OriginList *CallList = getOriginsList(*Call);
  if (!CallList)
    return;
  const Loan *L = createNewAllocLoan(FactMgr, CE);
  CurrentBlockFacts.push_back(
      FactMgr.createFact<IssueFact>(L->getID(), CallList->getOuterOriginID()));
}

// Whether a view of type E may be built from a scalar: a view class with a
// reference or pointer field (const int &r) may borrow one; a std view may
// not. Past the depth bound it may: a bound that answered no let a view
// class nested seven deep keep emplace_back's temporary.
static bool viewMayBorrowScalar(QualType E, unsigned Depth = 0) {
  if (Depth > 16)
    return true;
  const auto *RD = E->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition() || isInStlNamespace(RD))
    return false;
  for (const FieldDecl *F : RD->fields()) {
    QualType T = F->getType();
    if (T->isReferenceType() || T->isPointerType() ||
        (T->isRecordType() && viewMayBorrowScalar(T, Depth + 1)))
      return true;
  }
  for (const CXXBaseSpecifier &B : RD->bases())
    if (viewMayBorrowScalar(B.getType(), Depth + 1))
      return true;
  return false;
}

// Whether a constructor of E taking N arguments (or, for an aggregate, the
// field initialized from argument K) binds argument K, of type Src, to a
// const or rvalue reference of another type. The library then converts Src
// to a temporary inside its own call (emplace_back(short) for
// E(const int &)), and the element keeps the address of that temporary,
// which dies when the call returns. Past the depth bound it may.
static bool ctorBindsConvertedTemporary(QualType E, QualType Src, unsigned K,
                                        unsigned N, unsigned Depth = 0) {
  if (Depth > 16)
    return true;
  const auto *RD = E->getAsCXXRecordDecl();
  RD = RD ? RD->getDefinition() : nullptr;
  if (!RD)
    return false;
  auto Converts = [&](QualType R) {
    if (!R->isReferenceType() || R->isDependentType() ||
        (R->isLValueReferenceType() &&
         !R.getNonReferenceType().isConstQualified()))
      return false;
    QualType To =
        R.getNonReferenceType().getCanonicalType().getUnqualifiedType();
    QualType From = Src.getCanonicalType().getUnqualifiedType();
    if (To == From)
      return false;
    const auto *FromRD = From->getAsCXXRecordDecl();
    const auto *ToRD = To->getAsCXXRecordDecl();
    return !(FromRD && ToRD && FromRD->hasDefinition() &&
             FromRD->isDerivedFrom(ToRD));
  };
  if (RD->isAggregate()) {
    unsigned J = 0;
    for (const FieldDecl *F : RD->fields())
      if (J++ == K)
        return Converts(F->getType());
    return false;
  }
  for (const Decl *D : RD->decls()) {
    const auto *CD = dyn_cast<CXXConstructorDecl>(D);
    if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D))
      CD = dyn_cast<CXXConstructorDecl>(FTD->getTemplatedDecl());
    if (!CD || CD->isCopyOrMoveConstructor() || K >= CD->getNumParams() ||
        CD->getMinRequiredArguments() > N ||
        (N > CD->getNumParams() && !CD->isVariadic()))
      continue;
    if (Converts(CD->getParamDecl(K)->getType()))
      return true;
  }
  for (const CXXBaseSpecifier &B : RD->bases())
    if (ctorBindsConvertedTemporary(B.getType(), Src, K, N, Depth + 1))
      return true;
  return false;
}

// What a library construction hands E's constructor from an argument of
// type T: T itself, or for an iterator, a pointer, or a std::optional the
// call converts from, the value it holds.
static QualType libraryValueType(QualType T) {
  if (T->isPointerType())
    return T->getPointeeType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !isInStlNamespace(RD))
    return {};
  IdentifierInfo &II = RD->getASTContext().Idents.get("value_type");
  for (const NamedDecl *D : RD->lookup(&II))
    if (const auto *TD = dyn_cast<TypedefNameDecl>(D))
      return TD->getUnderlyingType().getNonReferenceType();
  return {};
}

// Whether building E from argument I of the library call FD may bind a
// conversion temporary the library makes (see ctorBindsConvertedTemporary).
// A copy or move of E needs none. Forwarded arguments (emplace, make_unique)
// reach the constructor together; an iterator or an optional to convert
// from hands it one value.
static bool libraryBuildConverts(QualType E, const FunctionDecl &FD,
                                 ArrayRef<const Expr *> Args, unsigned I) {
  const auto *ERD = E->getAsCXXRecordDecl();
  if (!ERD)
    return false;
  QualType T = Args[I]->getType().getNonReferenceType();
  auto IsE = [&](QualType S) {
    const auto *SRD = S.isNull() ? nullptr : S->getAsCXXRecordDecl();
    return SRD && (SRD->getCanonicalDecl() == ERD->getCanonicalDecl() ||
                   (SRD->hasDefinition() && SRD->isDerivedFrom(ERD)));
  };
  if (isForwardingParam(FD, getParamForArg(FD, I)) && !T->isPointerType() &&
      !isLibraryIteratorType(T)) {
    if (IsE(T))
      return false;
    unsigned K, N;
    forwardedPosition(FD, Args, I, K, N);
    return ctorBindsConvertedTemporary(E, T, K, N);
  }
  QualType V = libraryValueType(T);
  if (V.isNull() || IsE(V))
    return false;
  return ctorBindsConvertedTemporary(E, V, 0, 1);
}

// The innermost Len levels of L: what a value of the element view borrows,
// under the levels of a reference, an iterator or a variable's storage.
static OriginList *viewLevels(OriginList *L, unsigned Len) {
  while (L && L->getLength() > Len)
    L = L->peelOuterOrigin();
  return L && L->getLength() == Len ? L : nullptr;
}

// Multi-borrow values (Safe C++). A value of a type that
// holdsSeveralWritableOwningViews (vector<span<Node>>, array<NodeView, 2>, a
// span of them) is tracked as ONE origin holding the loans of all its
// elements, so the checker never compares two elements with each other.
// Invariant: the elements of every such value are pairwise disjoint under
// safeCXXMayOverlap, the test the mutable-argument rule uses, so a function
// given the value may write through one element while it reads another.
// Established: checkMultiBorrowEntry runs at every point a borrow is added
// (the library's one-element insertions and element-building constructors,
// a braced list, v[i] = view), before the flow, comparing the new borrows
// with those the origin already holds and with each other.
// Preserved: a copy or move of the whole value (same elements), permuting
// (sort, swap of two elements), removing (erase, clear), reading.
// Dropped, so refused: anything that may put one view in several elements
// (vector(n, v), assign/resize/insert with a count, fill, a callable that
// writes elements, a range the checker cannot see into); these are Fill.
// A view class with several borrow fields gets the same property from the
// mutable-argument rule on its constructor (its fields cannot be reassigned).
// A value returned by a call the checker cannot follow (a declaration only)
// keeps Sema's type ban; statics may not hold views at all.
void FactsGenerator::checkMultiBorrowEntry(
    const Expr *At, OriginList *Target, ArrayRef<MultiBorrowSource> Sources) {
  using VE = SafeCXXCallFact::ViewEntry;
  llvm::SmallVector<SafeCXXCallFact::Arg, 4> Out;
  // Every element of a multi-borrow value can move memory (the type says
  // so), so each is a mutable borrow to borrowsConflict.
  auto Add = [&](OriginID O, const Expr *X, VE K) {
    SafeCXXCallFact::Arg A{
        O, X, SafeCXXCallFact::ArgKind::Mutable, -1, false, false, false};
    A.Entry = K;
    Out.push_back(A);
  };
  if (Target)
    Add(Target->getOuterOriginID(), At, VE::Target);
  bool Any = false;
  for (const MultiBorrowSource &S : Sources)
    if (S.K != VE::None && S.K != VE::Target) {
      Add(S.OID, S.E, S.K);
      Any = true;
    }
  if (Any)
    CurrentBlockFacts.push_back(FactMgr.createFact<SafeCXXCallFact>(
        At, FactMgr.copyArray<SafeCXXCallFact::Arg>(Out), -1));
}

void FactsGenerator::invalidateViewContainer(const Expr *Container,
                                             const Expr *Change) {
  if (OriginList *L = getOriginsList(*Container))
    CurrentBlockFacts.push_back(FactMgr.createFact<InvalidateOriginFact>(
        L->getOuterOriginID(), Change, /*InteriorOnly=*/false));
}

bool FactsGenerator::flowFromElementView(const Expr *Call, OriginList *CallList,
                                         OriginList *ArgList, QualType E,
                                         bool Interior, bool AnyDepth,
                                         bool Kill) {
  unsigned N = getNumLifetimeParams(E);
  unsigned ELen = 1 + (N >= 2 ? N : 0);
  OriginList *Elems = viewLevels(ArgList, ELen);
  OriginList *Target = viewLevels(ArgList, ELen + 1);
  if (!Elems || !Target)
    return false;
  QualType R = Call->getType();
  QualType RV = getSafeCXXCarriedView(R);
  OriginID Result = CallList->getOuterOriginID();
  // A span, iterator, pointer or reference to the elements: it points into
  // the storage, and its elements still borrow what they did.
  if (isSameSafeCXXView(RV, E) && CallList->getLength() > ELen) {
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Result, Target->getOuterOriginID(), Kill, Interior, nullptr, AnyDepth));
    if (OriginList *Dst = viewLevels(CallList, ELen))
      flow(Dst, Elems, /*Kill=*/false);
    return true;
  }
  // An element read out (a copy of a view, or something a view's method
  // gives) borrows what the elements borrow; the storage only when the
  // result can point at the element object itself. A user view class with
  // plain fields may hand out a view of those fields. Clearing the container
  // then does not end it, but ending what an element viewed does.
  CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
      Result, Elems->getOuterOriginID(), Kill, /*Interior=*/false, nullptr,
      /*AnyDepth=*/true));
  const CXXRecordDecl *ERD = E->getAsCXXRecordDecl();
  if (Call->isGLValue() || R->isPointerType() || RV.isNull() ||
      viewMayBorrowScalar(RV) ||
      (ERD && !isInStlNamespace(ERD) && viewHasPlainFields(ERD)))
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Result, Target->getOuterOriginID(), /*KillDest=*/false,
        /*Interior=*/true, nullptr, /*AnyDepth=*/true));
  return true;
}

void FactsGenerator::handleSafeCXXViewContainerCall(
    const Expr *Call, const FunctionDecl *FD, ArrayRef<const Expr *> RawArgs,
    ViewContainerStep Step) {
  if (!FD || !isInStlNamespace(FD))
    return;
  // A method of a container's internal base (optional::reset) is called on
  // the container itself.
  llvm::SmallVector<const Expr *, 4> Args;
  for (const Expr *A : RawArgs) {
    const Expr *C = A;
    while (const auto *ICE = dyn_cast<ImplicitCastExpr>(C)) {
      CastKind K = ICE->getCastKind();
      if (K != CK_DerivedToBase && K != CK_UncheckedDerivedToBase &&
          K != CK_NoOp)
        break;
      C = ICE->getSubExpr();
    }
    Args.push_back(getSafeCXXViewSource(C->getType()).isNull() ? A : C);
  }
  // The element view: from a container among the arguments, or the
  // container the call builds or returns.
  QualType E = getSafeCXXViewSource(Call->getType());
  for (unsigned I = 0; E.isNull() && I < Args.size(); ++I)
    E = getSafeCXXViewSource(Args[I]->getType());
  if (E.isNull())
    return;
  // A view with several lifetime parameters has one origin for all it
  // borrows and one per parameter.
  unsigned N = getNumLifetimeParams(E);
  unsigned ELen = 1 + (N >= 2 ? N : 0);
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  bool ObjectArg = hasImplicitObjectArg(*FD);
  // A std::pmr container keeps the memory resource it was built with
  // (safe-c-lean SafeCxx/Pmr.lean, St.post): assignment and clear() leave it
  // in place, so its borrow never starts over, and the source's resource
  // does not enter it (the elements are rebuilt on the target's). A copy is
  // on the default resource (select_on_container_copy_construction), so it
  // borrows nothing. Only a move takes the source's resource.
  if (MD && isSafeCXXAllocatorView(E)) {
    if (Step == ViewContainerStep::Replace)
      return;
    bool Assign = MD->isCopyAssignmentOperator() ||
                  MD->isMoveAssignmentOperator() ||
                  MD->getOverloadedOperator() == OO_Equal;
    if (Assign && Step != ViewContainerStep::Result)
      return;
    // What enters a std::pmr container through a member is rebuilt on its
    // resource (uses-allocator construction); a swap, splice or merge is
    // accepted only between containers on one resource (Sema).
    if (!isa<CXXConstructorDecl>(MD) && Step != ViewContainerStep::Result &&
        isSafeCXXAllocatorView(
            getSafeCXXContainedView(MD->getThisType()->getPointeeType())))
      return;
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(MD);
        Ctor && Ctor->isCopyConstructor() && Step == ViewContainerStep::Result)
      return;
  }
  // A span or an iterator only views the elements: the call cannot add to
  // a container through it (Sema allows it only where the call permutes).
  auto IsContainer = [&](const Expr *A) {
    return isSafeCXXViewContainer(A->getType()) &&
           isSameSafeCXXView(getSafeCXXContainedView(A->getType()), E);
  };
  // A container the call may change: a non-const method's object, or a
  // non-const reference parameter (std::swap, std::ranges::fill).
  auto IsTarget = [&](unsigned I) {
    if (!IsContainer(Args[I]) || !Args[I]->isGLValue())
      return false;
    if (I == 0 && ObjectArg)
      return MD && !MD->isConst();
    const ParmVarDecl *P = getParamForArg(*FD, I);
    return P && P->getType()->isReferenceType() &&
           !P->getType().getNonReferenceType().isConstQualified();
  };
  // The library's own smart pointer conversion (unique_ptr<Base> from
  // unique_ptr<Derived>) moves the pointer and runs no constructor of the
  // element, so the element borrows what the derived object borrows.
  auto CarriesE = [&](QualType T) {
    QualType C = getSafeCXXCarriedView(T);
    if (isSameSafeCXXView(C, E))
      return true;
    const auto *Owner = T.getNonReferenceType()->getAsCXXRecordDecl();
    const auto *CD = C.isNull() ? nullptr : C->getAsCXXRecordDecl();
    const auto *ED = E->getAsCXXRecordDecl();
    auto IsSmart = [](const CXXRecordDecl *RD) {
      return RD && isInStlNamespace(RD) && RD->getIdentifier() &&
             (RD->getName() == "unique_ptr" || RD->getName() == "shared_ptr");
    };
    return MD && IsSmart(MD->getParent()) && IsSmart(Owner) && CD && ED &&
           CD->isDerivedFrom(ED) &&
           getNumLifetimeParams(C) == getNumLifetimeParams(E);
  };
  // Loans on what lives only during the call (a callable's by-value copy, a
  // conversion temporary the library makes): Dst borrows parameter P, which
  // ends after every flow of the call, so its own uses of the elements are
  // fine.
  llvm::SmallVector<const ParmVarDecl *, 2> CallScoped;
  auto LendCallScoped = [&](OriginList *Dst, const ParmVarDecl *P,
                            const Expr *A) {
    OriginID O = FactMgr.getOriginMgr().createDetachedOrigin(A);
    const Loan *L = FactMgr.getLoanMgr().createLoan(AccessPath(P), A);
    CurrentBlockFacts.push_back(FactMgr.createFact<IssueFact>(L->getID(), O));
    CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
        Dst->getOuterOriginID(), O, /*KillDest=*/false, /*Interior=*/true,
        nullptr, /*AnyDepth=*/true));
    if (!llvm::is_contained(CallScoped, P))
      CallScoped.push_back(P);
  };
  auto ExpireCallScoped = [&] {
    for (const ParmVarDecl *P : CallScoped)
      CurrentBlockFacts.push_back(
          FactMgr.createFact<ExpireFact>(AccessPath(P), Call->getEndLoc()));
  };
  // Adds what argument I may put into the elements to Dst.
  auto FlowFrom = [&](OriginList *Dst, unsigned I) {
    OriginList *ArgList = getOriginsList(*Args[I]);
    if (!ArgList)
      return;
    // A view, a container of them, a reference or an iterator to one: its
    // elements' borrows, level by level. Not an object of the element class
    // itself that a template forwards to a constructor that may keep its
    // address (template <class T> N(T&) is no copy constructor).
    if (CarriesE(Args[I]->getType()) &&
        !(FD->getPrimaryTemplate() &&
          Args[I]->getType().getNonReferenceType()->getAsCXXRecordDecl() ==
              E->getAsCXXRecordDecl() &&
          buildsTrustedFromAddress(E, *FD, Args, I))) {
      if (OriginList *Src = viewLevels(ArgList, ELen))
        flow(Dst, Src, /*Kill=*/false);
      return;
    }
    // Anything else handed to a template (emplace's arguments, optional's
    // converting constructor, a generator) may become part of an element
    // inside the library: the elements borrow all of it, at any depth.
    const ParmVarDecl *P = getParamForArg(*FD, I);
    if (!P || !FD->getPrimaryTemplate())
      return;
    if (libraryBuildConverts(E, *FD, Args, I))
      LendCallScoped(Dst, P, Args[I]);
    QualType T = Args[I]->getType().getNonReferenceType();
    // A scalar lends its address to any element that may borrow a scalar.
    // Which constructor the library picks, and whether it copies the scalar,
    // is not worked out: doing so let conversions through (round 20).
    if (T->isScalarType() && !T->isPointerType() &&
        !viewMayBorrowScalar(E))
      return;
    // A view is copied into the element, which borrows what it points at,
    // never the view object itself (a view class may not refer to a view).
    // An __unsafe element class's constructor is its own code and may keep
    // the argument's address (NameRef(const Name&)), as a direct
    // construction may (T9), unless it is a copy or move.
    if (Args[I]->isGLValue() && isGslPointerType(T) &&
        !buildsTrustedFromAddress(E, *FD, Args, I))
      ArgList = ArgList->peelOuterOrigin();
    for (OriginList *L = ArgList; L; L = L->peelOuterOrigin())
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dst->getOuterOriginID(), L->getOuterOriginID(), /*KillDest=*/false,
          /*Interior=*/true, nullptr, /*AnyDepth=*/true));
  };
  // How argument J enters a container of several views that can write
  // elements owning memory (holdsSeveralWritableOwningViews). OneElement: the
  // call adds one element built from its arguments. Lends: J is a callable
  // whose calls may put views into the elements.
  using VE = SafeCXXCallFact::ViewEntry;
  // A member of container X that adds one element: X grows (std::array, of
  // fixed size, has none: its fill writes every element), and the call takes
  // no count (assign(n, v), resize(n, v), insert(pos, n, v) copy v n times).
  auto AddsOneElement = [&](const Expr *X) {
    if (!MD || !ObjectArg)
      return false;
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        X->getType().getNonReferenceType()->getAsCXXRecordDecl());
    if (!CTSD || llvm::any_of(CTSD->getTemplateArgs().asArray(),
                              [](const TemplateArgument &A) {
                                return A.getKind() ==
                                       TemplateArgument::Integral;
                              }))
      return false;
    return llvm::none_of(FD->parameters(), [](const ParmVarDecl *P) {
      return P->getType()->isIntegralOrEnumerationType();
    });
  };
  auto EntryOf = [&](unsigned J, bool OneElement, bool Lends) {
    // The object of an algorithm object's operator() (std::ranges::sort) is
    // the function being called, not something it adds.
    QualType T = Args[J]->getType().getNonReferenceType();
    if (MD && MD->getOverloadedOperator() == OO_Call &&
        T->getAsCXXRecordDecl() &&
        T->getAsCXXRecordDecl()->getCanonicalDecl() ==
            MD->getParent()->getCanonicalDecl())
      return VE::None;
    if (CarriesE(Args[J]->getType())) {
      // One view lands in one element only where the call adds one.
      if (T.getCanonicalType().getUnqualifiedType() == E)
        return OneElement ? VE::Compare : VE::Fill;
      // A position into the container adds nothing; another container's
      // elements, or a range of them, are compared with the ones here.
      return isSafeCXXPositionArg(FD, J) ? VE::None : VE::Compare;
    }
    // FlowFrom adds nothing else outside a template.
    const ParmVarDecl *P = getParamForArg(*FD, J);
    if (!P || !FD->getPrimaryTemplate())
      return VE::None;
    // The library's own stateless function objects (std::identity,
    // std::ranges::less) take their arguments by forwarding reference but
    // store nothing in them.
    const auto *CRD = T->getAsCXXRecordDecl();
    bool LibraryFunctor =
        CRD && isInStlNamespace(CRD) && CRD->hasDefinition() && CRD->isEmpty();
    if (Lends && !LibraryFunctor)
      return VE::Fill;
    // What emplace_back forwards builds the one element it adds.
    if (OneElement && isForwardingParam(*FD, P))
      return VE::Compare;
    // A count, or a callable that cannot put views into the elements.
    if (T->isScalarType() && !T->isPointerType())
      return VE::None;
    const auto *RD = T->getAsCXXRecordDecl();
    if (RD &&
        (RD->isLambda() || isStdCallableWrapperType(RD) ||
         !RD->lookup(
                AC.getASTContext().DeclarationNames.getCXXOperatorName(OO_Call))
              .empty()))
      return VE::None;
    // A tag (std::in_place, std::from_range) or the library's allocator.
    if (RD && isInStlNamespace(RD) && RD->hasDefinition() && RD->isEmpty())
      return VE::None;
    // Anything else (std::views::repeat(v, 2)) may make several elements of
    // one view.
    return VE::Fill;
  };
  // The view-entry check for the views the call adds to Target (null for a
  // container the call builds).
  auto CheckEntry = [&](OriginList *Target,
                        llvm::function_ref<VE(unsigned)> KindOf) {
    llvm::SmallVector<MultiBorrowSource, 4> Out;
    for (unsigned J = 0; J < Args.size(); ++J) {
      VE K = KindOf(J);
      OriginList *L = getOriginsList(*Args[J]);
      // A callable with no state of its own can still copy one element over
      // another.
      if (K == VE::Fill && !L && Target) {
        Out.push_back({Target->getOuterOriginID(), Args[J], K});
        continue;
      }
      // With no origins the argument holds no borrow to put anywhere.
      if (K == VE::None || !L)
        continue;
      if (CarriesE(Args[J]->getType())) {
        if (OriginList *Src = viewLevels(L, ELen))
          Out.push_back({Src->getOuterOriginID(), Args[J], K});
        continue;
      }
      for (; L; L = L->peelOuterOrigin())
        Out.push_back({L->getOuterOriginID(), Args[J], K});
    }
    checkMultiBorrowEntry(Call, Target, Out);
  };
  if (Step == ViewContainerStep::Replace) {
    // operator= replaces every element and clear() and reset() leave none,
    // without reading the old ones: the container's borrows start over
    // before the call's uses. Not for v = v, whose source is the same
    // origins.
    bool Replaces = MD && (MD->isCopyAssignmentOperator() ||
                           MD->isMoveAssignmentOperator() ||
                           MD->getOverloadedOperator() == OO_Equal ||
                           (MD->getIdentifier() && (MD->getName() == "clear" ||
                                                    MD->getName() == "reset")));
    if (!Replaces || !ObjectArg || Args.empty() || !IsTarget(0))
      return;
    // An element whose own assignment is user code (an __unsafe class's, or
    // one written by hand) may keep its old borrows, as on a variable: the
    // container keeps them too. An __unsafe class's destructor may read
    // them, so clear() and reset() use them first.
    if (const auto *ERD = E->getAsCXXRecordDecl();
        ERD && !isInStlNamespace(ERD)) {
      const CXXRecordDecl *Def = ERD->getDefinition();
      bool UserAssign =
          isSafeCXXTrustedClass(ERD) ||
          (Def && llvm::any_of(Def->methods(), [](const CXXMethodDecl *M) {
             return (M->isCopyAssignmentOperator() ||
                     M->isMoveAssignmentOperator()) &&
                    M->isUserProvided();
           }));
      // o = std::nullopt empties o as o.reset() does.
      const auto *SrcRD =
          Args.size() == 2
              ? Args[1]->getType().getNonReferenceType()->getAsCXXRecordDecl()
              : nullptr;
      bool Empties = SrcRD && SrcRD->getIdentifier() &&
                     SrcRD->getName() == "nullopt_t" && isInStlNamespace(SrcRD);
      if (UserAssign && MD->getOverloadedOperator() == OO_Equal && !Empties)
        return;
      if (isSafeCXXTrustedClass(ERD))
        handleUse(Args[0]);
    }
    const auto *Self = dyn_cast<DeclRefExpr>(Args[0]->IgnoreParenImpCasts());
    for (unsigned J = 1; J < Args.size(); ++J)
      if (const auto *D = dyn_cast<DeclRefExpr>(Args[J]->IgnoreParenImpCasts());
          D && Self && D->getDecl() == Self->getDecl())
        return;
    OriginList *Dst = getOriginsList(*Args[0]);
    for (Dst = Dst ? viewLevels(Dst, ELen) : nullptr; Dst;
         Dst = Dst->peelOuterOrigin())
      CurrentBlockFacts.push_back(
          FactMgr.createFact<KillOriginFact>(Dst->getOuterOriginID()));
    return;
  }
  if (Step == ViewContainerStep::Add || Step == ViewContainerStep::Check) {
    // A callable the algorithm takes by value is copied into its parameter,
    // which dies when the call returns. Its own state (a by-value capture, a
    // functor's member, what a std::function holds) can be lent to the
    // elements as a direct call g(x) lends g's: through a non-const reference
    // parameter, or through what it returns (generate). That loan is on the
    // parameter, so it ends with the call. std::ref(g) lends g itself, which
    // the reference_wrapper's origins already carry.
    StringRef AlgName = libraryAlgorithmName(FD);
    bool ResultIntoElements =
        AlgName == "generate" || AlgName == "generate_n" ||
        (AlgName == "transform" && isInPlaceTransformCall(FD, Args));
    // Whether argument J is a callable whose calls may put borrows into the
    // elements.
    auto CallableLends = [&](unsigned J) {
      const ParmVarDecl *P = getParamForArg(*FD, J);
      if (AlgName.empty() || !P)
        return false;
      QualType T = P->getType().getNonReferenceType();
      // Only a call that can store a borrow puts one into the elements;
      // writing plain data through a view it is given does not.
      if (callableMayStoreBorrows(T, safeCXXLibraryElementType(Args)))
        return true;
      const auto *RD = T->getAsCXXRecordDecl();
      return ResultIntoElements && RD &&
             (RD->isLambda() || isStdCallableWrapperType(RD) ||
              !RD->lookup(
                     AC.getASTContext().DeclarationNames.getCXXOperatorName(
                         OO_Call))
                   .empty());
    };
    auto LendCallableCopy = [&](OriginList *Dst, unsigned J) {
      const ParmVarDecl *P = getParamForArg(*FD, J);
      if (!P || P->getType()->isReferenceType() || !CallableLends(J))
        return;
      const auto *RD = P->getType()->getAsCXXRecordDecl();
      // An empty class (std::identity, a lambda without captures) has no
      // state to lend, and one holding only references (a lambda capturing
      // by reference) lends what they refer to, which its origins carry.
      if (!RD || RD->isEmpty() ||
          (RD->getIdentifier() && RD->getName() == "reference_wrapper"))
        return;
      if (RD->getNumBases() == 0 &&
          llvm::all_of(RD->fields(), [](const FieldDecl *F) {
            return F->getType()->isReferenceType();
          }))
        return;
      LendCallScoped(Dst, P, Args[J]);
    };
    for (unsigned I = 0; I < Args.size(); ++I) {
      if (!IsTarget(I))
        continue;
      llvm::SmallVector<const Expr *, 2> Objects;
      collectDenotedObjects(Args[I], Objects);
      for (const Expr *X : Objects) {
        OriginList *Dst = getOriginsList(*X);
        Dst = Dst ? viewLevels(Dst, ELen) : nullptr;
        if (!Dst)
          continue;
        if (Step == ViewContainerStep::Check) {
          if (holdsSeveralWritableOwningViews(X->getType()))
            CheckEntry(Dst, [&](unsigned J) {
              return J == I ? VE::None
                            : EntryOf(J, I == 0 && AddsOneElement(X),
                                      CallableLends(J));
            });
          continue;
        }
        size_t Before = CurrentBlockFacts.size();
        for (unsigned J = 0; J < Args.size(); ++J)
          if (J != I) {
            FlowFrom(Dst, J);
            LendCallableCopy(Dst, J);
          }
        // A reference to the container (const auto &r = v) holds a copy of
        // its borrows from when it was bound; once the container gains new
        // ones, that copy is stale, so the reference ends here.
        if (CurrentBlockFacts.size() != Before)
          invalidateViewContainer(X, Call);
      }
    }
    // for_each(X.begin(), X.end(), f) hands f each element of X as
    // ranges::for_each(X, f) does: if f may take one by non-const reference,
    // X's elements borrow what f lends. Sema allows such a call only on a
    // container variable X (no span, no reference), which the begin() names.
    if (libraryAlgorithmName(FD).empty() || !algorithmWritesInputs(FD, Args)) {
      if (Step == ViewContainerStep::Add)
        ExpireCallScoped();
      return;
    }
    llvm::SmallVector<LibraryParam, 8> Roles = getLibraryParamRoles(FD);
    for (unsigned I = 0; I < Args.size(); ++I) {
      const ParmVarDecl *P = getParamForArg(*FD, I);
      if (!P || P->getFunctionScopeIndex() >= Roles.size() ||
          Roles[P->getFunctionScopeIndex()].Role !=
              LibraryParamRole::RangeBegin)
        continue;
      const Expr *X = rangeBaseExpr(Args[I]);
      for (const auto *ICE = dyn_cast_or_null<ImplicitCastExpr>(X);
           ICE && ICE->getCastKind() == CK_NoOp;
           ICE = dyn_cast<ImplicitCastExpr>(X))
        X = ICE->getSubExpr();
      if (!X || !IsContainer(X) || !X->isGLValue())
        continue;
      OriginList *Dst = getOriginsList(*X);
      Dst = Dst ? viewLevels(Dst, ELen) : nullptr;
      if (!Dst)
        continue;
      if (Step == ViewContainerStep::Check) {
        if (holdsSeveralWritableOwningViews(X->getType()))
          CheckEntry(Dst, [&](unsigned J) {
            return CallableLends(J) ? EntryOf(J, false, true) : VE::None;
          });
        continue;
      }
      size_t Before = CurrentBlockFacts.size();
      for (unsigned J = 0; J < Args.size(); ++J)
        if (CallableLends(J)) {
          FlowFrom(Dst, J);
          LendCallableCopy(Dst, J);
        }
      if (CurrentBlockFacts.size() != Before)
        invalidateViewContainer(X, Call);
    }
    ExpireCallScoped();
    return;
  }
  // The result: a container the call builds or returns, or an element, a
  // reference, pointer or iterator to one, takes the borrows of every
  // container argument and of what may become an element.
  if (!isSameSafeCXXView(getSafeCXXCarriedView(Call->getType()), E))
    return;
  OriginList *CallList = getOriginsList(*Call);
  OriginList *Dst = CallList ? viewLevels(CallList, ELen) : nullptr;
  if (!Dst)
    return;
  // A container the library builds: from other containers' elements (a
  // copy, a range) whose own views are disjoint, compared with each other,
  // never from one view (vector(n, v) holds it n times). std::exchange(c, d)
  // returns c's old value whole ([utility.exchange]), built from no other
  // argument; d enters c, checked above as a swap's arguments are.
  bool OldValueOfFirst =
      FD->getIdentifier() && FD->getName() == "exchange" && Args.size() == 2;
  if (!Call->isGLValue() && holdsSeveralWritableOwningViews(Call->getType()))
    CheckEntry(nullptr, [&](unsigned J) {
      if (OldValueOfFirst && J != 0)
        return VE::None;
      VE K = EntryOf(J, /*OneElement=*/false, /*Lends=*/false);
      return K == VE::Compare && !isLibraryIteratorType(
                                     Args[J]->getType().getNonReferenceType())
                 ? VE::Pairwise
                 : K;
    });
  for (unsigned I = 0; I < Args.size(); ++I)
    FlowFrom(Dst, I);
  ExpireCallScoped();
}

void FactsGenerator::handleFunctionCall(const Expr *Call,
                                        bool IsGslConstruction) {
  FunctionCallInfo CallInfo(Call);
  llvm::ArrayRef<const Expr *> Args = CallInfo.Args;
  // Safe C++ records the call's invalidations before its argument uses, so a
  // call that both modifies an object and is handed a borrow into it
  // (f(v, v[0]), s.add(s.v[0])) is rejected, as Rust rejects &mut plus &.
  bool SafeCXX = AC.getASTContext().getLangOpts().SafeCXX;
  const FunctionDecl *FD = getDeclWithMergedLifetimeBoundAttrs(CallInfo.FD);
  // A position (v.erase(it)) is consumed by the call, so it is used before
  // the call changes the container.
  llvm::SmallVector<bool, 4> UsedEarly(Args.size(), false);
  if (SafeCXX && FD) {
    for (unsigned I = 0; I < Args.size(); ++I)
      // The copied element is read before the container changes (see
      // copiedValueArg).
      if (isSafeCXXPositionArg(FD, I) || (I > 0 && isSafeCXXOwnerReplace(FD)) ||
          (int)I == copiedValueArg(FD, Args)) {
        handleUse(Args[I]);
        UsedEarly[I] = true;
      }
    handleInvalidatingCall(Call, FD, Args);
    handleSafeCXXCallArgs(Call, FD, Args);
    handleSafeCXXViewContainerCall(Call, FD, Args, ViewContainerStep::Replace);
    handleSafeCXXViewContainerCall(Call, FD, Args, ViewContainerStep::Check);
  }
  // A temporary that code of its own (a method of it, or a function outside
  // the library) is given may be made to borrow more than it was built with;
  // its destructor uses that too. The library only moves or copies from one.
  if (SafeCXX && FD)
    for (unsigned I = 0; I < Args.size(); ++I) {
      // Not IgnoreParenImpCasts, which looks through the temporary itself.
      const Expr *A = Args[I];
      while (const auto *ICE = dyn_cast<ImplicitCastExpr>(A->IgnoreParens()))
        A = ICE->getSubExpr();
      if (const auto *MTE =
              dyn_cast<MaterializeTemporaryExpr>(A->IgnoreParens()))
        if (const CXXBindTemporaryExpr *BTE =
                getBoundTemporary(MTE->getSubExpr());
            BTE &&
            (!isInStlNamespace(FD) || (I == 0 && hasImplicitObjectArg(*FD))))
          ChangedTemporaries[BTE] = MTE;
    }
  // The callee may dereference any argument to any depth.
  for (unsigned I = 0; I < Args.size(); ++I)
    if (!UsedEarly[I])
      handleUse(Args[I]);
  if (!CallInfo.FD)
    return;
  OriginList *CallList = getOriginsList(*Call);
  // Ignore functions returning values with no origin.
  if (!FD)
    return;
  if (!SafeCXX)
    handleInvalidatingCall(Call, FD, Args);
  handleDestructiveCall(Call, FD, Args);
  handleMovedArgsInCall(FD, Args);
  handleImplicitObjectFieldUses(Call, FD);
  handleLifetimeCaptureBy(FD, Args);
  if (SafeCXX)
    handleSafeCXXOutParamFlow(FD, Args);
  handleFreeingCall(Call, FD, Args);
  handleAllocatingCall(Call, FD);
  if (SafeCXX)
    handleSafeCXXViewContainerCall(Call, FD, Args, ViewContainerStep::Add);
  if (SafeCXX && handleSafeCXXTrustedCall(Call, FD, Args, CallList))
    return;
  if (!CallList)
    return;
  if (isStdReferenceCast(FD)) {
    assert(Args.size() == 1 &&
           "std reference cast builtins take exactly one argument");
    // std reference-cast functions like std::move return a result that refers
    // to the same object as the argument, so propagate the full origins.
    flow(CallList, getOriginsList(*Args[0]), /*Kill=*/true);
    return;
  }
  auto shouldTrackPointerImplicitObjectArg = [FD, &Args](unsigned I) -> bool {
    if (I != 0 || !hasObjectArg(*FD))
      return false;
    // A by-value explicit object parameter takes a prvalue copy, which is
    // handled as an ordinary argument below.
    if (!hasImplicitObjectArg(*FD) && !Args[0]->isGLValue())
      return false;
    const auto *Method = cast<CXXMethodDecl>(FD);
    return isGslPointerType(Method->getFunctionObjectParameterType()) &&
           shouldTrackImplicitObjectArg(*Args[0], Method,
                                        /*RunningUnderLifetimeSafety=*/true);
  };
  if (Args.empty())
    return;
  // Safe C++: a call's result that borrows from an argument may point
  // anywhere inside it (an element, a buffer), so it holds interior loans.
  // An assignment operator returns the object itself.
  // A view class may point anywhere in what its constructor is given (the
  // object, or a view or iterator into it), so it borrows at any depth.
  bool ViewCtor = false;
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD))
    ViewCtor = isSafeCXXViewClass(Ctor->getParent());
  bool InteriorCall = SafeCXX && !isNormalAssignmentOperator(FD);
  // One element step for the library's element access (v[0], front(),
  // begin(), a string_view or span of a container); any depth for every
  // other call that borrows from an argument.
  bool AnyDepthCall = SafeCXX && !isSafeCXXElementStep(FD, IsGslConstruction);
  // Through a view or iterator (*it, s[i], sv.substr) the result is in the
  // region the view already names, not one level further in.
  auto InteriorFrom = [&](const Expr *Arg) {
    // A raw pointer (p->front()) points at an object, so a call on it goes
    // one step in, as on the object itself.
    // A view class may point deeper into what it is given, even a view.
    QualType T = Arg->getType();
    return InteriorCall &&
           (ViewCtor || !isPointerLikeType(T) || T->isPointerType());
  };
  bool KillSrc = true;
  // Safe C++: a [[clang::lifetimes]] contract says which lifetime parameters
  // of the result (or the constructed object) each argument binds; they
  // start empty and each argument adds to the ones it binds.
  std::optional<llvm::SmallVector<LifetimeBinding, 4>> Contract;
  const OriginManager &OM = FactMgr.getOriginMgr();
  OriginID ResultAll = CallList->getOuterOriginID();
  unsigned ResultParams = 0;
  if (SafeCXX) {
    Contract = getLifetimeContract(FD);
    ResultParams = OM.getNumParamOrigins(ResultAll);
    if (Contract)
      for (unsigned J = 0; J < ResultParams; ++J)
        CurrentBlockFacts.push_back(FactMgr.createFact<KillOriginFact>(
            OM.getParamOrigin(ResultAll, J)));
  }
  auto HandleArg = [&](unsigned I) {
    OriginList *ArgList = getOriginsList(*Args[I]);
    if (!ArgList)
      return;
    // Safe C++: the result carries what the view object borrows, wherever it
    // is (a variable, a temporary, *this), and no borrow of the object. So
    // does a result (a reference too) whose contract names lifetime
    // parameters of the class.
    // `this` on a view class's method names the object and everything it
    // borrows.
    bool ClassParamContract =
        Contract && llvm::any_of(*Contract, [&](const LifetimeBinding &B) {
          return B.Kind == LifetimeBinding::ClassParam ||
                 (B.Kind == LifetimeBinding::This &&
                  isSafeCXXViewClass(cast<CXXMethodDecl>(FD)->getParent()));
        });
    if (I == 0 && SafeCXX && hasImplicitObjectArg(*FD) &&
        (safeCXXResultBorrowsViewTargets(FD) || ClassParamContract)) {
      OriginList *Target = ArgList->peelOuterOrigin();
      if (!Target)
        return;
      // A contract naming lifetime parameters of the class hands out only
      // what the object borrows under them.
      bool Named = false;
      if (Contract)
        for (const LifetimeBinding &B : *Contract) {
          if (B.Kind == LifetimeBinding::Param)
            continue;
          Named = true;
          // `this` borrows the object itself and all it borrows.
          llvm::SmallVector<OriginID, 2> Srcs;
          if (B.Kind == LifetimeBinding::This)
            Srcs = {ArgList->getOuterOriginID(), Target->getOuterOriginID()};
          else
            Srcs = {paramOrigin(Target->getOuterOriginID(), B.Index)};
          for (OriginID Src : Srcs) {
            Fact *F = FactMgr.createFact<OriginFlowFact>(
                ResultAll, Src, KillSrc, /*Interior=*/true, nullptr,
                /*AnyDepth=*/true);
            ParamExempt.insert(F);
            CurrentBlockFacts.push_back(F);
            KillSrc = false;
            for (unsigned J = 0; J < ResultParams; ++J)
              if (bindsLifetimeParam(B, J))
                CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
                    OM.getParamOrigin(ResultAll, J), Src, /*KillDest=*/false,
                    /*Interior=*/true, nullptr, /*AnyDepth=*/true));
          }
        }
      if (!Named) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), Target->getOuterOriginID(), KillSrc,
            /*Interior=*/true, nullptr, /*AnyDepth=*/true));
        KillSrc = false;
      }
      return;
    }
    // A named lambda that captures by reference is a struct of references:
    // its result may borrow what the captures name (auto f = [&] { return
    // v[0]; }; int &r = f();), not only the closure object, which the
    // ordinary rules below add.
    if (I == 0 && SafeCXX && hasImplicitObjectArg(*FD) &&
        isSafeCXXBorrowingClosure(cast<CXXMethodDecl>(FD)->getParent()))
      if (OriginList *Caps =
              Args[0]->isGLValue() ? ArgList->peelOuterOrigin() : ArgList) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), Caps->getOuterOriginID(), KillSrc,
            /*Interior=*/true, nullptr, /*AnyDepth=*/true));
        KillSrc = false;
      }
    bool ShouldTrackArg = getTrackedArgInfo(FD, Args, I).has_value();
    // The object of p->f() is a pointer value; it stands for *p, and what *p
    // borrows is one level in, as for an object given as a glvalue.
    bool ArrowObject = SafeCXX && I == 0 && hasImplicitObjectArg(*FD) &&
                       !Args[I]->isGLValue() &&
                       Args[I]->getType()->isPointerType();
    QualType ArgObjTy = ArrowObject ? Args[I]->getType()->getPointeeType()
                                    : Args[I]->getType();
    if (IsGslConstruction) {
      // TODO: document with code example.
      // std::string_view(const std::string_view& from)
      if (isGslPointerType(Args[I]->getType())) {
        assert(!Args[I]->isGLValue() || ArgList->getLength() >= 2);
        ArgList = readValue(Args[I]);
      }
      if (isGslOwnerType(Args[I]->getType()) &&
          (Args.size() == 1 || ShouldTrackArg)) {
        // The constructed gsl::Pointer borrows from the Owner's storage, not
        // from what the Owner itself borrows, so only the outermost origin is
        // needed.
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), ArgList->getOuterOriginID(), KillSrc,
            InteriorFrom(Args[I]), nullptr, AnyDepthCall));
        KillSrc = false;
      } else if (ShouldTrackArg) {
        // Only flow the outer origin here. For lifetimebound args in
        // gsl::Pointer construction, we do not have enough information to
        // safely match inner origins, so the source and
        // destination origin lists may have different lengths.
        // FIXME: Handle origin-shape mismatches gracefully so we can also flow
        // inner origins.
        // Safe C++: a standard lock built from a standard mutex refers to the
        // mutex itself, not into it: a call that changes the mutex
        // (cv.wait(mu)) leaves the lock valid; ending or moving the mutex
        // still ends it. Only locks and mutexes: this once covered any
        // library view of a plain object, and a range class slipped through
        // (round 19).
        bool WholeObject = SafeCXX && isa<CXXConstructorDecl>(FD) &&
                           isStdLockOfMutex(cast<CXXConstructorDecl>(FD),
                                            Args[I]->getType()) &&
                           Args[I]->isGLValue();
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), ArgList->getOuterOriginID(), KillSrc,
            InteriorFrom(Args[I]) && !WholeObject, nullptr,
            AnyDepthCall && !WholeObject));
        KillSrc = false;
      }
    } else if (const ParmVarDecl *PVD =
                   SafeCXX && ShouldTrackArg && Args[I]->isGLValue() &&
                           isSafeCXXLibraryDefaultTie(FD)
                       ? getParamForArg(*FD, I)
                       : nullptr;
               PVD && PVD->getType()->isRValueReferenceType() &&
               !PVD->getType().getNonReferenceType().isConstQualified()) {
      // Safe C++: a temporary handed to the library by rvalue reference
      // (wrap_all(make_task(x)), result(U &&) with an int) is moved in, as if
      // by value: the result takes what the object borrows, not a borrow of
      // the temporary. A named object (std::move(t), static_cast<T &&>(t))
      // may instead be kept by reference, so the result borrows it too.
      const Expr *A = Args[I]->IgnoreParens();
      while (const auto *ICE = dyn_cast<ImplicitCastExpr>(A))
        A = ICE->getSubExpr()->IgnoreParens();
      if (OriginList *Held = ArgList->peelOuterOrigin()) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), Held->getOuterOriginID(), KillSrc,
            /*Interior=*/false, nullptr, /*AnyDepth=*/true));
        KillSrc = false;
      }
      if (!isa<MaterializeTemporaryExpr>(A)) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), ArgList->getOuterOriginID(),
            KillSrc, InteriorFrom(Args[I]), nullptr, AnyDepthCall));
        KillSrc = false;
      }
    } else if (shouldTrackPointerImplicitObjectArg(I) && SafeCXX &&
               returnsRefToOwnClass(cast<CXXMethodDecl>(FD)) &&
               Args[0]->isGLValue() &&
               ArgList->getLength() == CallList->getLength()) {
      // Safe C++: ++it hands back the iterator object itself, so the result
      // borrows its storage and, one level in, what it points into. Peeling
      // as below would let const It &f(It it) { return ++it; } return a
      // reference to the parameter.
      bool Outer = true;
      for (OriginList *D = CallList, *Src = ArgList; D && Src;
           D = D->peelOuterOrigin(), Src = Src->peelOuterOrigin()) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            D->getOuterOriginID(), Src->getOuterOriginID(), KillSrc,
            Outer && InteriorFrom(Args[I]), nullptr, AnyDepthCall));
        Outer = false;
      }
      KillSrc = false;
    } else if (shouldTrackPointerImplicitObjectArg(I)) {
      assert(ArgList->getLength() >= 2 &&
             "Object arg of pointer type should have at least two origins");
      // See through the GSLPointer reference to see the pointer's value.
      // Safe C++: a view class's begin(), end() and operator* give something
      // inside the whole objects it refers to, like its other methods.
      bool ViewOf =
          SafeCXX && isSafeCXXViewClass(cast<CXXMethodDecl>(FD)->getParent());
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          CallList->getOuterOriginID(),
          ArgList->peelOuterOrigin()->getOuterOriginID(), KillSrc,
          InteriorFrom(Args[I]) || ViewOf, nullptr, AnyDepthCall || ViewOf));
      KillSrc = false;
      if (ViewOf && viewHasPlainFields(cast<CXXMethodDecl>(FD)->getParent()))
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), ArgList->getOuterOriginID(),
            /*KillDest=*/false));
    } else if (ShouldTrackArg && SafeCXX &&
               ArgList->getLength() == CallList->getLength()) {
      // Safe C++: the result has the argument's shape (std::max of two views
      // returns one of them by reference), so it borrows at every level.
      bool Outer = true;
      for (OriginList *D = CallList, *Src = ArgList; D && Src;
           D = D->peelOuterOrigin(), Src = Src->peelOuterOrigin()) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            D->getOuterOriginID(), Src->getOuterOriginID(), KillSrc,
            Outer && InteriorFrom(Args[I]), nullptr, AnyDepthCall));
        Outer = false;
      }
      KillSrc = false;
    } else if (QualType E = ShouldTrackArg && SafeCXX
                                ? getSafeCXXViewSource(
                                      Args[I]->getType().getNonReferenceType())
                                : QualType();
               !E.isNull() && isGslPointerType(Args[I]->getType()) &&
               flowFromElementView(Call, CallList, ArgList, E,
                                   InteriorFrom(Args[I]), AnyDepthCall,
                                   KillSrc)) {
      KillSrc = false;
    } else if (ShouldTrackArg && SafeCXX &&
               (Args[I]->isGLValue() || ArrowObject) &&
               (isPointerLikeType(ArgObjTy) ||
                // A container of views lends what its elements borrow.
                !getSafeCXXContainedView(ArgObjTy).isNull()) &&
               (ArgList->getLength() == CallList->getLength() + 1 ||
                // A value with several lifetime parameters has more levels
                // than the result, but the same targets.
                (ArgList->peelOuterOrigin() &&
                 OM.getNumParamOrigins(
                     ArgList->peelOuterOrigin()->getOuterOriginID())))) {
      // Safe C++: a call on a view or iterator variable (sv.substr, it + 1,
      // sp[3]) borrows what the view points into, not the variable. A view
      // class's methods return something inside the whole objects it refers
      // to.
      const auto *ViewMD = dyn_cast<CXXMethodDecl>(FD);
      bool InsideTarget = I == 0 && ViewMD && hasImplicitObjectArg(*ViewMD) &&
                          isSafeCXXViewClass(ViewMD->getParent());
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          CallList->getOuterOriginID(),
          ArgList->peelOuterOrigin()->getOuterOriginID(), KillSrc, InsideTarget,
          nullptr, /*AnyDepth=*/true));
      // A reference to one of the fields (std::get<1>(p) of a pair of views)
      // names a view, which holds what the value borrows.
      if (Call->isGLValue())
        for (OriginList *L = CallList->peelOuterOrigin(); L;
             L = L->peelOuterOrigin())
          CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
              L->getOuterOriginID(),
              ArgList->peelOuterOrigin()->getOuterOriginID(), KillSrc,
              InsideTarget, nullptr, /*AnyDepth=*/true));
      KillSrc = false;
      // A container holds its elements: a reference or pointer result, or a
      // view that can point at a scalar inside an element, may borrow the
      // container itself too.
      if (isSafeCXXViewContainer(ArgObjTy)) {
        QualType R = Call->getType();
        QualType RV = getSafeCXXCarriedView(R);
        if (Call->isGLValue() || R->isPointerType() || RV.isNull() ||
            viewMayBorrowScalar(RV))
          CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
              CallList->getOuterOriginID(), ArgList->getOuterOriginID(),
              /*KillDest=*/false, /*Interior=*/true, nullptr,
              /*AnyDepth=*/true));
      }
      // It may also return one of the view's own plain fields, so it borrows
      // the view object too.
      if (InsideTarget && viewHasPlainFields(ViewMD->getParent()))
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            CallList->getOuterOriginID(), ArgList->getOuterOriginID(),
            /*KillDest=*/false));
    } else if (ShouldTrackArg) {
      // Lifetimebound on a non-GSL-ctor function means the returned
      // pointer/reference itself must not outlive the arguments. This
      // only constrains the top-level origin.
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          CallList->getOuterOriginID(), ArgList->getOuterOriginID(), KillSrc,
          InteriorFrom(Args[I]), nullptr, AnyDepthCall));
      KillSrc = false;
    }
  };
  for (unsigned I = 0; I < Args.size(); ++I) {
    size_t First = CurrentBlockFacts.size();
    HandleArg(I);
    if (Contract && ResultParams)
      bindContractParams(Call, FD, CallList, I, First);
  }
  if (SafeCXX)
    handleSafeCXXViewContainerCall(Call, FD, Args, ViewContainerStep::Result);
}

// Safe C++: whether a by-value parameter of class type T may lend its own
// state (a by-value capture, a functor's field, what a std::function holds)
// through a call the callee makes on it: a member that may give a borrow to
// a non-const reference or pointer argument, or return one. The parameter is
// a copy that dies when the callee returns, so what it lends ends there.
// Library types other than the callable wrappers only lend what the callee
// asks for directly, which T6 (a) leaves to the author.
static bool byValueParamMayLend(QualType T,
                                llvm::function_ref<bool(QualType)> MayHold,
                                unsigned Depth = 0) {
  const auto *RD = T->getAsCXXRecordDecl();
  RD = RD ? RD->getDefinition() : nullptr;
  if (!RD || RD->isEmpty())
    return false;
  // Too deep to follow: assume it may lend.
  if (Depth > 8)
    return true;
  // Only references, or a view class's views: they lend what they refer to,
  // which their origins carry.
  if (isSafeCXXViewClass(RD) && !viewHasPlainFields(RD))
    return false;
  if (RD->getNumBases() == 0 &&
      llvm::all_of(RD->fields(), [](const FieldDecl *F) {
        return F->getType()->isReferenceType();
      }))
    return false;
  auto MayGive = [&](QualType Q) {
    return Q->isDependentType() || Q->isUndeducedType() ||
           Q->isReferenceType() || Q->isPointerType() || MayHold(Q);
  };
  auto Lends = [&](const FunctionProtoType *FPT) {
    if (!FPT)
      return true;
    if (!FPT->getReturnType()->isVoidType() && MayGive(FPT->getReturnType()))
      return true;
    return llvm::any_of(FPT->getParamTypes(), [&](QualType P) {
      if (!P->isReferenceType() && !P->isPointerType())
        return P->isDependentType();
      QualType Pointee = P->getPointeeType();
      return !Pointee.isConstQualified() && MayGive(Pointee);
    });
  };
  if (isStdCallableWrapperType(RD)) {
    const auto *TS = dyn_cast<ClassTemplateSpecializationDecl>(RD);
    if (!TS || TS->getTemplateArgs().size() != 1 ||
        TS->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return true;
    return Lends(
        TS->getTemplateArgs()[0].getAsType()->getAs<FunctionProtoType>());
  }
  if (isInStlNamespace(RD))
    return false;
  for (const Decl *D : RD->decls()) {
    const auto *FD = dyn_cast<FunctionDecl>(D);
    if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D))
      FD = FTD->getTemplatedDecl();
    if (const auto *USD = dyn_cast<UsingShadowDecl>(D))
      FD =
          dyn_cast_or_null<FunctionDecl>(USD->getTargetDecl()->getAsFunction());
    const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
    if (!MD || MD->isStatic() ||
        isa<CXXConstructorDecl, CXXDestructorDecl>(MD) ||
        MD->isCopyAssignmentOperator() || MD->isMoveAssignmentOperator())
      continue;
    if (Lends(MD->getType()->getAs<FunctionProtoType>()))
      return true;
  }
  for (const CXXBaseSpecifier &B : RD->bases())
    if (byValueParamMayLend(B.getType(), MayHold, Depth + 1))
      return true;
  return false;
}

// Safe C++: what an __unsafe class's code may do with borrows is not checked,
// so calls into it and objects of it are taken at their worst.
// - A member's result (and an object the constructor builds) may borrow the
//   object itself, whatever it borrows, and whatever any argument can lend,
//   at any depth.
// - An object of the class taken by non-const reference, by any function, may
//   be given any of those borrows (an assignment, a reset). So may the object
//   of the class's own assignment operator.
// - A by-value parameter that may lend its own state (byValueParamMayLend) is
//   lent as a loan on the parameter, which ends with the call: the object
//   and the result may not be used after it.
// Returns true when the call was a member of such a class.
bool FactsGenerator::handleSafeCXXTrustedCall(const Expr *Call,
                                              const FunctionDecl *FD,
                                              ArrayRef<const Expr *> Args,
                                              OriginList *CallList) {
  llvm::SmallVector<std::pair<const ParmVarDecl *, OriginID>, 2> ParamLoans;
  auto LendParams = [&] {
    if (!ParamLoans.empty())
      return;
    auto MayHold = [&](QualType Q) { return hasOrigins(Q); };
    for (unsigned I = 0; I < Args.size(); ++I) {
      const ParmVarDecl *P = getParamForArg(*FD, I);
      if (!P || P->getType()->isReferenceType() ||
          !byValueParamMayLend(P->getType(), MayHold))
        continue;
      OriginID O = FactMgr.getOriginMgr().createDetachedOrigin(Args[I]);
      const Loan *L = FactMgr.getLoanMgr().createLoan(AccessPath(P), Args[I]);
      CurrentBlockFacts.push_back(FactMgr.createFact<IssueFact>(L->getID(), O));
      ParamLoans.push_back({P, O});
    }
  };
  // Every level of every argument but Skip (an object given borrows is not
  // taken to borrow itself).
  auto AllLevels = [&](const Expr *Skip, auto &&Each) {
    for (const Expr *A : Args)
      if (A != Skip)
        for (OriginList *L = getOriginsList(*A); L; L = L->peelOuterOrigin())
          Each(L->getOuterOriginID());
  };
  auto FlowAllInto = [&](OriginList *Dst, bool Kill, const Expr *Skip) {
    if (Dst)
      LendParams();
    for (; Dst; Dst = Dst->peelOuterOrigin()) {
      bool K = Kill;
      AllLevels(Skip, [&](OriginID Src) {
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            Dst->getOuterOriginID(), Src, K, /*Interior=*/true, nullptr,
            /*AnyDepth=*/true));
        K = false;
      });
      for (const auto &[P, O] : ParamLoans)
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            Dst->getOuterOriginID(), O, /*KillDest=*/false, /*Interior=*/true,
            nullptr, /*AnyDepth=*/true));
    }
  };
  // After every flow of the call, so its own uses are fine.
  auto ExpireParams = [&] {
    for (const auto &[P, O] : ParamLoans)
      CurrentBlockFacts.push_back(
          FactMgr.createFact<ExpireFact>(AccessPath(P), Call->getEndLoc()));
  };
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  // The class's own copy or move assignment copies what the source borrows,
  // as its copy constructor does.
  if (MD &&
      (MD->isCopyAssignmentOperator() || MD->isMoveAssignmentOperator()) &&
      hasImplicitObjectArg(*MD) && Args.size() == 2 &&
      isSafeCXXTrustedClass(MD->getParent())) {
    OriginList *Dst = getSafeCXXTrustedTarget(Args[0]);
    OriginList *Src = getOriginsList(*Args[1]);
    if (Src && Args[1]->isGLValue())
      Src = Src->peelOuterOrigin();
    if (Dst && Src)
      CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
          Dst->getOuterOriginID(), Src->getOuterOriginID(),
          /*KillDest=*/false));
    if (CallList)
      flow(CallList, getOriginsList(*Args[0]), /*Kill=*/true);
    return true;
  }
  for (unsigned I = 0; I < Args.size(); ++I) {
    const ParmVarDecl *P = getParamForArg(*FD, I);
    QualType T;
    if (P)
      T = P->getType();
    // The object of a non-const member: the member may store into it
    // whatever its arguments lend (std::swap(*this, o), an __unsafe Init(s)).
    else if (I == 0 && MD && hasImplicitObjectArg(*MD) &&
             isSafeCXXTrustedClass(MD->getParent()))
      T = AC.getASTContext().getLValueReferenceType(
          MD->getFunctionObjectParameterType());
    if (T.isNull() || !T->isReferenceType() ||
        T.getNonReferenceType().isConstQualified() ||
        !isSafeCXXTrustedClass(T.getNonReferenceType()->getAsCXXRecordDecl()))
      continue;
    FlowAllInto(getSafeCXXTrustedTarget(Args[I]), /*Kill=*/false, Args[I]);
  }
  if (!getSafeCXXTrustedClassOf(FD)) {
    ExpireParams();
    return false;
  }
  FlowAllInto(CallList, /*Kill=*/true, nullptr);
  ExpireParams();
  return true;
}

// Safe C++: the origins holding what the __unsafe class object E (a glvalue,
// or a pointer to it) borrows, where new borrows given to it must go. An
// element reached through its container's variable (v[i], *o, o.value(),
// u->m()) is the container's elements: the container then borrows them too,
// as for a view (Sema refuses any other reference that could receive them).
OriginList *FactsGenerator::getSafeCXXTrustedTarget(const Expr *E) {
  // A cast to a base (d.Reset(s) for an inherited Reset, d passed as Base&)
  // has origins that are a copy of the object's: the borrows must reach the
  // object itself.
  while (const auto *CE = dyn_cast<CastExpr>(E->IgnoreParens())) {
    CastKind K = CE->getCastKind();
    if (K != CK_DerivedToBase && K != CK_UncheckedDerivedToBase && K != CK_NoOp)
      break;
    E = CE->getSubExpr();
  }
  E = E->IgnoreParens();
  // *this, or this as a member call's object (through a cast to a base):
  // the method's own 'this', which stays live to the exit (handleExitBlock).
  const Expr *Bare = E->IgnoreParenImpCasts();
  if (const auto *UO = dyn_cast<UnaryOperator>(Bare);
      UO && UO->getOpcode() == UO_Deref)
    Bare = UO->getSubExpr()->IgnoreParenImpCasts();
  if (isa<CXXThisExpr>(Bare))
    E = Bare;
  OriginList *L = getOriginsList(*E);
  if (!L)
    return nullptr;
  bool Ptr = E->getType()->isPointerType();
  if (E->isGLValue() || Ptr)
    L = L->peelOuterOrigin();
  if (!L)
    return nullptr;
  const Expr *Obj = getSafeCXXElementContainer(E);
  if (auto OC = getSafeCXXCall(E->IgnoreParenImpCasts());
      !Obj && Ptr && OC && OC->getOperator() == OO_Arrow &&
      OC->getNumArgs() == 1 && isSafeCXXViewContainer(OC->getArg(0)->getType()))
    // A const operator-> (unique_ptr's, shared_ptr's) is given u through a
    // cast to const, whose origins are a copy of u's: the variable's own.
    Obj = OC->getArg(0)->IgnoreParenImpCasts();
  if (!Obj)
    return L;
  OriginList *Elems = getOriginsList(*Obj);
  while (Elems && Elems->getLength() > L->getLength())
    Elems = Elems->peelOuterOrigin();
  return Elems && Elems->getLength() == L->getLength() ? Elems : L;
}

void FactsGenerator::bindContractParams(const Expr *Call,
                                        const FunctionDecl *FD,
                                        OriginList *CallList, unsigned Arg,
                                        size_t FirstFact) {
  const OriginManager &OM = FactMgr.getOriginMgr();
  OriginID All = CallList->getOuterOriginID();
  unsigned N = OM.getNumParamOrigins(All);
  auto Contract = getLifetimeContract(FD);
  if (!N || !Contract)
    return;
  bool IsObject = Arg == 0 && hasImplicitObjectArg(*FD);
  const ParmVarDecl *P = getParamForArg(*FD, Arg);
  llvm::SmallVector<bool, 4> Bound(N, false);
  for (const LifetimeBinding &B : *Contract) {
    bool Match = IsObject ? B.Kind == LifetimeBinding::This
                          : P && B.Kind == LifetimeBinding::Param &&
                                B.Index == P->getFunctionScopeIndex();
    if (Match)
      for (unsigned J = 0; J < N; ++J)
        Bound[J] |= bindsLifetimeParam(B, J);
  }
  // What the argument gave the result as a whole goes to the parameters it
  // binds, and only those.
  for (size_t K = FirstFact, End = CurrentBlockFacts.size(); K < End; ++K) {
    const auto *OF = CurrentBlockFacts[K]->getAs<OriginFlowFact>();
    if (!OF || OF->getDestOriginID() != All ||
        ParamExempt.contains(CurrentBlockFacts[K]))
      continue;
    ParamExempt.insert(CurrentBlockFacts[K]);
    for (unsigned J = 0; J < N; ++J)
      if (Bound[J])
        CurrentBlockFacts.push_back(FactMgr.createFact<OriginFlowFact>(
            OM.getParamOrigin(All, J), OF->getSrcOriginID(),
            /*KillDest=*/false, OF->isInterior(), OF->getField(),
            OF->isAnyDepth()));
  }
}

/// Checks if the expression is a `void("__lifetime_test_point_...")` cast.
/// If so, creates a `TestPointFact` and returns true.
bool FactsGenerator::handleTestPoint(const CXXFunctionalCastExpr *FCE) {
  if (!FCE->getType()->isVoidType())
    return false;

  const auto *SubExpr = ignoreParensAndImpCasts(FCE->getSubExpr());
  if (const auto *SL = dyn_cast<StringLiteral>(SubExpr)) {
    llvm::StringRef LiteralValue = SL->getString();
    const std::string Prefix = "__lifetime_test_point_";

    if (LiteralValue.starts_with(Prefix)) {
      StringRef Annotation = LiteralValue.drop_front(Prefix.length());
      CurrentBlockFacts.push_back(
          FactMgr.createFact<TestPointFact>(Annotation));
      return true;
    }
  }
  return false;
}

bool FactsGenerator::namesDeclStorage(const OriginList *List) const {
  return FactMgr.getOriginMgr()
      .getOrigin(List->getOuterOriginID())
      .NamesDeclStorage;
}

void FactsGenerator::handleAccess(const Expr *E) {
  OriginList *List = getOriginsList(*E);
  if (!List || namesDeclStorage(List))
    return;
  CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(
      *E,
      FactMgr.getOriginMgr().createSingleOriginList(List->getOuterOriginID())));
}

void FactsGenerator::handleUse(const Expr *E) {
  OriginList *List = getOriginsList(*E);
  if (List && namesDeclStorage(List))
    List = List->peelOuterOrigin();
  if (List)
    CurrentBlockFacts.push_back(FactMgr.createFact<UseFact>(*E, List));
}

// Issues a placeholder loan (this->field) for each origin-carrying field of the
// class and its bases. It represents the storage the field refers to, as
// opposed to the field itself (covered by $this).
void FactsGenerator::issueFieldPlaceholderLoans(
    const CXXRecordDecl *ClassDef, llvm::SmallVectorImpl<Fact *> &Facts) {
  assert(ClassDef && "class methods have a defined parent");
  // Eagerly instantiated methods may see their class still being defined.
  assert(ClassDef->isCompleteDefinition() || ClassDef->isBeingDefined());
  auto IssueForRecord = [&](const CXXRecordDecl *RD) {
    for (const FieldDecl *Field : RD->fields()) {
      // Skip private fields of bases as they cannot be named in ClassDef.
      if (RD != ClassDef && Field->getAccess() == AS_private)
        continue;

      if (Field->isAnonymousStructOrUnion()) {
        if (const CXXRecordDecl *Sub = Field->getType()->getAsCXXRecordDecl()) {
          if (const CXXRecordDecl *SubDef = Sub->getDefinition()) {
            // Anonymous records cannot have base classes and they can only have
            // public fields. Sema rejects them with an error otherwise.
            issueFieldPlaceholderLoans(SubDef, Facts);
            continue;
          }
        }
      }
      OriginList *FieldList = getOriginsList(*Field);
      if (!FieldList)
        continue;
      // Safe C++: the origin of a std::unique_ptr or std::vector field of
      // __unsafe objects is what those objects borrow, not storage the field
      // points into. Before the call that is only what *this borrows, outside
      // the object, which the caller keeps alive and from the arguments (T13).
      // So the field starts empty, as a local of its type does; a placeholder
      // on the field would make every non-const call through it end a borrow
      // of the field's own storage.
      if (isSafeCXXTrustedClass(RD) &&
          isSafeCXXTrustedOwnerType(Field->getType()))
        continue;
      const Loan *L = FactMgr.getLoanMgr().createPlaceholderLoan(Field);
      Facts.push_back(FactMgr.createFact<IssueFact>(
          L->getID(), FieldList->getOuterOriginID()));
    }
    return true;
  };
  IssueForRecord(ClassDef);
  ClassDef->forallBases(IssueForRecord);
}

// Creates an IssueFact for a new placeholder loan for each pointer or reference
// parameter, the implicit 'this', and (if enabled) each origin-carrying field
// at the function's entry.
llvm::SmallVector<Fact *> FactsGenerator::issuePlaceholderLoans() {
  const auto *FD = dyn_cast<FunctionDecl>(AC.getDecl());
  if (!FD)
    return {};

  llvm::SmallVector<Fact *> PlaceholderLoanFacts;
  if (auto ThisOrigins = FactMgr.getOriginMgr().getThisOrigins()) {
    OriginList *List = *ThisOrigins;
    const auto *MD = cast<CXXMethodDecl>(FD);
    const Loan *L = FactMgr.getLoanMgr().createPlaceholderLoan(MD);
    PlaceholderLoanFacts.push_back(
        FactMgr.createFact<IssueFact>(L->getID(), List->getOuterOriginID()));
    if ((LSOpts.IssueFieldPlaceholderLoans || LSOpts.CheckFieldOriginEscape) &&
        !isa<CXXConstructorDecl>(MD))
      issueFieldPlaceholderLoans(MD->getParent()->getDefinition(),
                                 PlaceholderLoanFacts);
    // Safe C++: inside a view class's method, what *this borrows is reached
    // through $this (its field v_ refers to $this.v_). The view object's own
    // origin holds $this.**, so a call on *this (even a const one: a view's
    // constness is shallow), a copy of *this or *this passed on counts as
    // writing through every borrow the view holds, as it does from outside.
    // Like a parameter's P.**, it stands for the targets, not the object, so
    // returning a copy of *this returns only what the view borrows.
    if (AC.getASTContext().getLangOpts().SafeCXX &&
        isSafeCXXViewClass(MD->getParent()))
      if (OriginList *Obj = List->peelOuterOrigin()) {
        const Loan *TL = FactMgr.getLoanMgr().createLoan(AccessPath(
            AccessPath(L->getAccessPath()), PathElement::getAnyDepth()));
        FactMgr.getLoanMgr().markThisTargetsLoan(TL->getID());
        PlaceholderLoanFacts.push_back(FactMgr.createFact<IssueFact>(
            TL->getID(), Obj->getOuterOriginID()));
      }
    // Safe C++: what *this borrows under each lifetime parameter, for a call
    // on *this or a copy of it. A placeholder for a field of that parameter
    // stands for all of them; the checker reads a field's loan as its
    // parameter.
    const OriginManager &OM = FactMgr.getOriginMgr();
    if (OriginList *Obj = List->peelOuterOrigin();
        Obj && !isa<CXXConstructorDecl>(MD) &&
        OM.getNumParamOrigins(Obj->getOuterOriginID())) {
      OriginID All = Obj->getOuterOriginID();
      for (const FieldDecl *F : MD->getParent()->getDefinition()->fields()) {
        std::optional<unsigned> C = getFieldLifetimeParam(F);
        if (!C)
          continue;
        OriginID P = OM.getParamOrigin(All, *C);
        if (llvm::any_of(PlaceholderLoanFacts, [&](const Fact *X) {
              const auto *IF = X->getAs<IssueFact>();
              return IF && IF->getOriginID() == P;
            }))
          continue;
        const Loan *FL = FactMgr.getLoanMgr().createPlaceholderLoan(F);
        PlaceholderLoanFacts.push_back(
            FactMgr.createFact<IssueFact>(FL->getID(), P));
        Fact *ToAll = FactMgr.createFact<OriginFlowFact>(All, P,
                                                         /*KillDest=*/false);
        ParamExempt.insert(ToAll);
        PlaceholderLoanFacts.push_back(ToAll);
      }
    }
  }
  // Safe C++: a caller may pass any two iterators of one container type from
  // the same container (they are taken as a range), so they may point at the
  // same element. Each gets the others' loans too: a change through one ends
  // borrows taken through the other.
  llvm::StringMap<llvm::SmallVector<std::pair<OriginID, LoanID>, 2>>
      IterGroups;
  bool GroupIters = AC.getASTContext().getLangOpts().SafeCXX &&
                    !isInStlNamespace(FD);
  PrintingPolicy PP(AC.getASTContext().getLangOpts());
  for (const ParmVarDecl *PVD : FD->parameters()) {
    OriginList *List = getOriginsList(*PVD);
    if (!List)
      continue;
    const Loan *L = FactMgr.getLoanMgr().createPlaceholderLoan(PVD);
    PlaceholderLoanFacts.push_back(
        FactMgr.createFact<IssueFact>(L->getID(), List->getOuterOriginID()));
    QualType PT = PVD->getType()
                      .getNonReferenceType()
                      .getUnqualifiedType()
                      .getCanonicalType();
    if (GroupIters && isLibraryIteratorType(PT)) {
      // iterator and const_iterator differ only in a const on the element,
      // as the call site groups them.
      std::string Key = PT.getAsString(PP);
      for (size_t P; (P = Key.find("const ")) != std::string::npos;)
        Key.erase(P, 6);
      IterGroups[Key].push_back({List->getOuterOriginID(), L->getID()});
    }
    // Safe C++: every inner level of a parameter's origins gets a loan on
    // what that level points into (P.**, then P.**.** one level further).
    // A reference to a view: a view class method returns the view's targets
    // without the reference's own loan, so without it returning b.get() for
    // a const Src& b would not count as returning from b. A view of views by
    // value (span<span<T>>, span<V> for a view class V): the elements'
    // borrows are an inner level, and without a loan there a write through
    // ps[0][0] could not end a borrow taken through ps[0][0] before it.
    if (AC.getASTContext().getLangOpts().SafeCXX) {
      const Loan *Outer = L;
      for (OriginList *Inner = List->peelOuterOrigin(); Inner;
           Inner = Inner->peelOuterOrigin()) {
        const Loan *IL = FactMgr.getLoanMgr().createLoan(AccessPath(
            AccessPath(Outer->getAccessPath()), PathElement::getAnyDepth()));
        Outer = IL;
        FactMgr.getLoanMgr().markParamTargetsLoan(IL->getID());
        PlaceholderLoanFacts.push_back(FactMgr.createFact<IssueFact>(
            IL->getID(), Inner->getOuterOriginID()));
      }
    }
  }
  // An IssueFact replaces an origin's loans, so the others' are added with a
  // flow that keeps them.
  for (const auto &G : IterGroups)
    for (const auto &[O, _] : G.second)
      for (const auto &[Other, OL] : G.second)
        if (Other != O)
          PlaceholderLoanFacts.push_back(FactMgr.createFact<OriginFlowFact>(
              O, Other, /*Kill=*/false));
  // Safe C++: the library calls a library-callable function with no checked
  // call site, so it may pass one object as two arguments, or as an argument
  // and the object called. Each parameter and 'this' gets the others' loans,
  // as a range's iterators do above.
  // A function object's own call operator is called on the library's copy,
  // never on an element, so its 'this' is apart from its arguments; a swap
  // of two types is never handed one object twice.
  auto SwapOfTwoTypes = [&] {
    if (!FD->getIdentifier() || FD->getName() != "swap")
      return false;
    llvm::SmallPtrSet<const Type *, 2> Types;
    for (const ParmVarDecl *PVD : FD->parameters())
      Types.insert(PVD->getType()
                       .getNonReferenceType()
                       .getCanonicalType()
                       .getUnqualifiedType()
                       .getTypePtr());
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD); MD && MD->isInstance())
      Types.insert(
          AC.getASTContext().getCanonicalTagType(MD->getParent()).getTypePtr());
    return Types.size() > 1;
  };
  if (AC.getASTContext().getLangOpts().SafeCXX &&
      isSafeCXXLibraryCallable(FD) && !SwapOfTwoTypes()) {
    llvm::SmallVector<OriginID, 4> Shared;
    if (auto ThisOrigins = FactMgr.getOriginMgr().getThisOrigins();
        ThisOrigins && FD->getOverloadedOperator() != OO_Call)
      Shared.push_back((*ThisOrigins)->getOuterOriginID());
    // Every level: a const std::span<T>& and a std::span<T> by value reach
    // one element through different depths of their origin lists.
    for (const ParmVarDecl *PVD : FD->parameters())
      for (OriginList *L = getOriginsList(*PVD); L; L = L->peelOuterOrigin())
        Shared.push_back(L->getOuterOriginID());
    for (OriginID O : Shared)
      for (OriginID Other : Shared)
        if (Other != O)
          PlaceholderLoanFacts.push_back(
              FactMgr.createFact<OriginFlowFact>(O, Other, /*Kill=*/false));
  }
  return PlaceholderLoanFacts;
}

} // namespace clang::lifetimes::internal
