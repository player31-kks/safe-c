//===- LifetimeAnnotations.cpp -  -*--------------- C++------------------*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeAnnotations.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/IgnoreExpr.h"
#include "clang/AST/StmtCXX.h"
#include "clang/AST/Type.h"
#include "clang/AST/TypeLoc.h"
#include "clang/Analysis/AnyCall.h"
#include "clang/Basic/OperatorKinds.h"
#include "clang/Basic/SourceManager.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSet.h"

namespace clang::lifetimes {

const FunctionDecl *
getDeclWithMergedLifetimeBoundAttrs(const FunctionDecl *FD) {
  return FD != nullptr ? FD->getMostRecentDecl() : nullptr;
}

const CXXMethodDecl *
getDeclWithMergedLifetimeBoundAttrs(const CXXMethodDecl *CMD) {
  const FunctionDecl *FD = CMD;
  return cast_if_present<CXXMethodDecl>(
      getDeclWithMergedLifetimeBoundAttrs(FD));
}

bool isNormalAssignmentOperator(const FunctionDecl *FD) {
  OverloadedOperatorKind OO = FD->getDeclName().getCXXOverloadedOperator();
  bool IsAssignment = OO == OO_Equal || isCompoundAssignmentOperator(OO);
  if (!IsAssignment)
    return false;
  QualType RetT = FD->getReturnType();
  if (!RetT->isLValueReferenceType())
    return false;
  ASTContext &Ctx = FD->getASTContext();
  QualType LHST;
  auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (MD && MD->isCXXInstanceMember())
    LHST = Ctx.getLValueReferenceType(MD->getFunctionObjectParameterType());
  else
    LHST = FD->getParamDecl(0)->getType();
  return Ctx.hasSameType(RetT, LHST);
}

bool isAssignmentOperatorLifetimeBound(const CXXMethodDecl *CMD) {
  CMD = getDeclWithMergedLifetimeBoundAttrs(CMD);
  return CMD && isNormalAssignmentOperator(CMD) && CMD->param_size() == 1 &&
         CMD->getParamDecl(0)->hasAttr<clang::LifetimeBoundAttr>();
}

/// Check if a function has an attribute on its function type
/// (which represents the implicit 'this' parameter for methods).
/// Returns the attribute if found, nullptr otherwise.
template <typename AttrType>
static const AttrType *getAttrFromFunctionType(const FunctionDecl *FD) {
  const TypeSourceInfo *TSI = FD->getTypeSourceInfo();
  if (!TSI)
    return nullptr;
  TypeLoc TL = TSI->getTypeLoc();
  while (true) {
    auto ATL = TL.getAsAdjusted<AttributedTypeLoc>();
    if (!ATL)
      break;
    if (auto *Attr = ATL.getAttrAs<AttrType>())
      return Attr;
    TL = ATL.getModifiedLoc();
  }
  return nullptr;
}

template <typename AttrType>
static const AttrType *getImplicitObjectParamAttr(const FunctionDecl *FD) {
  // getDeclWithMergedLifetimeBoundAttrs just returns the most recent decl,
  // so it is perfectly safe to reuse for capture_by as well.
  FD = getDeclWithMergedLifetimeBoundAttrs(FD);
  // Attribute merging doesn't work well with attributes on function types (like
  // 'this' param). We need to check all redeclarations.
  auto CheckRedecls = [](const FunctionDecl *F) -> const AttrType * {
    for (const FunctionDecl *Redecl : F->redecls())
      if (const auto *Attr = getAttrFromFunctionType<AttrType>(Redecl))
        return Attr;
    return nullptr;
  };

  if (const auto *Attr = CheckRedecls(FD))
    return Attr;
  if (const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern())
    return CheckRedecls(Pattern);
  return nullptr;
}

const LifetimeBoundAttr *
getDirectImplicitObjectLifetimeBoundAttr(const FunctionDecl *FD) {
  return getAttrFromFunctionType<LifetimeBoundAttr>(FD);
}

const LifetimeBoundAttr *
getImplicitObjectParamLifetimeBoundAttr(const FunctionDecl *FD) {
  return getImplicitObjectParamAttr<LifetimeBoundAttr>(FD);
}

static bool canCarryBorrow(QualType T) {
  return T->isReferenceType() || T->isPointerType() || isGslPointerType(T) ||
         !getSafeCXXContainedView(T).isNull();
}

// A declaration whose body is elsewhere counts by its result type. What the
// body does with the parameters is not followed: a coroutine's real result
// is built by its promise, and the frame keeps them as long as it lives.
bool isSafeCXXCoroutine(const FunctionDecl *FD) {
  if (!FD || !FD->getASTContext().getLangOpts().SafeCXX)
    return false;
  if (const FunctionDecl *Def = FD->getDefinition();
      Def && isa_and_nonnull<CoroutineBodyStmt>(Def->getBody()))
    return true;
  if (const FunctionDecl *P = FD->getTemplateInstantiationPattern();
      P && isa_and_nonnull<CoroutineBodyStmt>(P->getBody()))
    return true;
  const auto *RD = FD->getReturnType()->getAsCXXRecordDecl();
  if (!RD || !(RD = RD->getDefinition()))
    return false;
  ASTContext &Ctx = FD->getASTContext();
  DeclContextLookupResult R = RD->lookup(&Ctx.Idents.get("promise_type"));
  if (R.empty())
    return false;
  // The promise's own get_return_object is given the promise, which lives
  // in the frame: the coroutine's callers see the frame as the result.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
    if (const auto *TD = dyn_cast<TypeDecl>(R.front());
        TD && Ctx.hasSameType(Ctx.getTypeDeclType(TD),
                              Ctx.getCanonicalTagType(MD->getParent())))
      return false;
  return true;
}

static bool canCarryAnyBorrow(QualType T) {
  return canCarryBorrow(T) || containsSafeCXXBorrow(T);
}

bool isSourceLocationStaticName(const FunctionDecl *FD) {
  const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
  const CXXRecordDecl *RD = MD ? MD->getParent() : nullptr;
  return MD && MD->getIdentifier() &&
         (MD->getName() == "file_name" || MD->getName() == "function_name") &&
         RD->getIdentifier() && RD->getName() == "source_location" &&
         isInStd(RD);
}

bool returnsRefToOwnClass(const CXXMethodDecl *MD) {
  if (!MD)
    return false;
  QualType R = MD->getReturnType();
  if (!R->isReferenceType() && !R->isPointerType())
    return false;
  const auto *RD = R->getPointeeType()->getAsCXXRecordDecl();
  return RD && RD->getCanonicalDecl() == MD->getParent()->getCanonicalDecl();
}

bool safeCXXElidedLifetimeBound(const FunctionDecl *FD) {
  if (!FD || !FD->getASTContext().getLangOpts().SafeCXX ||
      isa<CXXConstructorDecl>(FD) || !canCarryBorrow(FD->getReturnType()) ||
      isSourceLocationStaticName(FD))
    return false;
  // A std container of views handing out an element by value (value_or)
  // gives what the elements borrow, not a borrow of the container: the
  // container rules flow that.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      MD && MD->isInstance() && !FD->getReturnType()->isReferenceType()) {
    QualType E = getSafeCXXContainedView(MD->getThisType()->getPointeeType());
    if (!E.isNull() &&
        FD->getReturnType().getCanonicalType().getUnqualifiedType() == E)
      return false;
  }
  FD = getDeclWithMergedLifetimeBoundAttrs(FD);
  // Explicit annotations say exactly which parameters the result borrows.
  if (getLifetimeContract(FD))
    return false;
  for (const ParmVarDecl *P : FD->parameters())
    if (P->hasAttr<LifetimeBoundAttr>())
      return false;
  return !getImplicitObjectParamLifetimeBoundAttr(FD);
}

// The type a borrow points at: T for T&, T* and T itself (a view or iterator).
static QualType borrowedType(QualType T) {
  T = T.getNonReferenceType();
  if (T->isPointerType())
    T = T->getPointeeType();
  return T.getCanonicalType().getUnqualifiedType();
}

// Under elision, what a result borrows from. A method's result borrows from
// 'this' alone (Rust's rule for &self). A free function's result borrows from
// the parameters of its own type if any (an iterator from iterators, a T&
// from T&s), otherwise from every one that can carry a borrow. User bodies are
// checked against this, so they cannot return a borrow from anywhere else.
static bool elidedFromThisOnly(const FunctionDecl *FD) {
  // A lambda's own state is its captures; its result may as well come from
  // its parameters, and it cannot be annotated, so it gets both.
  // A callable object's operator() (a functor, or std::ranges::find) works
  // on its arguments, so it is treated like a free function.
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  return MD && MD->isImplicitObjectMemberFunction() &&
         !MD->getParent()->isLambda() && MD->getOverloadedOperator() != OO_Call;
}
// An immutable view (error_code) points at an object of a class one of its
// constructors takes by reference (error_category). Under elision its result
// borrows every parameter except one whose type provably cannot reach such an
// object at any depth: the walk covers fields, bases, every template argument
// (a container's element, a map's key and value, a function signature),
// pointee and element types. Anything it cannot see through (dependent,
// incomplete, void *, a class others may derive from with virtual
// functions) may reach one.
static bool mayReachReferent(QualType T, ArrayRef<const CXXRecordDecl *> Refs,
                             unsigned Depth,
                             llvm::SmallPtrSetImpl<const Type *> &Seen) {
  if (Depth > 16 || T.isNull())
    return true;
  T = T.getCanonicalType().getUnqualifiedType();
  if (T->isDependentType() || T->isIncompleteType() || T->isVoidType())
    return !T->isVoidType() || Depth > 0;
  if (!Seen.insert(T.getTypePtr()).second)
    return false;
  if (const auto *AT = T->getAs<AtomicType>())
    return mayReachReferent(AT->getValueType(), Refs, Depth + 1, Seen);
  if (T->isReferenceType() || T->isPointerType() || T->isMemberPointerType())
    return mayReachReferent(T->getPointeeType(), Refs, Depth + 1, Seen);
  if (T->isArrayType())
    return mayReachReferent(QualType(T->getPointeeOrArrayElementType(), 0),
                            Refs, Depth + 1, Seen);
  if (const auto *FT = T->getAs<FunctionProtoType>()) {
    if (mayReachReferent(FT->getReturnType(), Refs, Depth + 1, Seen))
      return true;
    for (QualType P : FT->getParamTypes())
      if (mayReachReferent(P, Refs, Depth + 1, Seen))
        return true;
    return false;
  }
  if (T->isBuiltinType() || T->isEnumeralType())
    return false;
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return true;
  if (isSafeCXXImmutableView(T))
    return true;
  const CXXRecordDecl *Def = RD->getDefinition();
  if (!Def)
    return true;
  for (const CXXRecordDecl *Ref : Refs)
    if (Def->getCanonicalDecl() == Ref->getCanonicalDecl() ||
        Def->isDerivedFrom(Ref))
      return true;
  // A reference to it may name a derived object holding anything.
  if (Def->isPolymorphic() && !Def->hasAttr<FinalAttr>())
    return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(Def))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Type &&
          mayReachReferent(A.getAsType(), Refs, Depth + 1, Seen))
        return true;
      if (A.getKind() == TemplateArgument::Pack)
        for (const TemplateArgument &P : A.pack_elements())
          if (P.getKind() != TemplateArgument::Type ||
              mayReachReferent(P.getAsType(), Refs, Depth + 1, Seen))
            return true;
      if (A.getKind() == TemplateArgument::Template ||
          A.getKind() == TemplateArgument::TemplateExpansion)
        return true;
    }
  for (const CXXBaseSpecifier &B : Def->bases())
    if (mayReachReferent(B.getType(), Refs, Depth + 1, Seen))
      return true;
  for (const FieldDecl *F : Def->fields())
    if (mayReachReferent(F->getType(), Refs, Depth + 1, Seen))
      return true;
  return false;
}

static bool canSupplyImmutableReferent(QualType View, QualType Source) {
  const auto *VRD = View->getAsCXXRecordDecl();
  if (!VRD || !VRD->hasDefinition())
    return true;
  llvm::SmallVector<const CXXRecordDecl *, 2> Refs;
  for (const CXXConstructorDecl *C : VRD->getDefinition()->ctors())
    for (const ParmVarDecl *P : C->parameters()) {
      QualType PT = P->getType();
      if (!PT->isReferenceType() && !PT->isPointerType())
        continue;
      const auto *Ref = PT->getPointeeType()->getAsCXXRecordDecl();
      if (Ref && Ref->getCanonicalDecl() != VRD->getCanonicalDecl())
        Refs.push_back(Ref);
    }
  llvm::SmallPtrSet<const Type *, 16> Seen;
  // The parameter itself is walked through its reference or pointer.
  return mayReachReferent(Source.getNonReferenceType(), Refs, 0, Seen);
}

static bool elidedSourceMatches(const FunctionDecl *FD, QualType Source) {
  QualType R = borrowedType(FD->getReturnType());
  auto Matches = [&](QualType T) { return borrowedType(T) == R; };
  if (isSafeCXXImmutableView(R)) {
    QualType V = getSafeCXXContainedView(R);
    return canSupplyImmutableReferent(V.isNull() ? R : V, Source);
  }
  // A container of views may be filled from anything (lex(v, s) adds tokens
  // of s to v), so it borrows from every parameter that can carry a borrow.
  if (isSafeCXXViewContainer(R))
    return !(R->isRecordType() &&
             Source.getNonReferenceType()->isScalarType());
  bool AnyMatch = llvm::any_of(FD->parameters(), [&](const ParmVarDecl *P) {
    return canCarryBorrow(P->getType()) && Matches(P->getType());
  });
  if (AnyMatch)
    return Matches(Source);
  // A view or iterator cannot point into a lone scalar (ranges::find(v, 1)).
  if (R->isRecordType() && Source.getNonReferenceType()->isScalarType())
    return false;
  return true;
}

bool implicitObjectParamIsLifetimeBound(const FunctionDecl *FD) {
  // A member coroutine's frame keeps this; a captureless lambda has none.
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
      MD && MD->isImplicitObjectMemberFunction() && isSafeCXXCoroutine(FD) &&
      !(MD->getParent()->isLambda() && MD->getParent()->capture_size() == 0))
    return true;
  if (getImplicitObjectParamLifetimeBoundAttr(FD))
    return true;
  // A library method returning a class that may hold borrows, with no stated
  // lifetimes: its result borrows the object too (fail closed).
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
      MD && MD->isImplicitObjectMemberFunction() &&
      !isa<CXXConstructorDecl>(MD) && isSafeCXXLibraryDefaultTie(MD))
    return true;
  // A [[clang::lifetimes]] contract names the object as `this`.
  if (auto Contract = getLifetimeContract(FD))
    return llvm::any_of(*Contract, [](const LifetimeBinding &B) {
      return B.Kind == LifetimeBinding::This;
    });
  // A library class's operator() borrows the object too, as any member's
  // result does: std::function, a std::bind result and the like own what they
  // hold (captures, bound arguments), so the result may point into them.
  // Only a library class with no state at all (an algorithm object such as
  // std::ranges::next, std::identity) has nothing for its result to point
  // into; a container rule that asks where an iterator came from would
  // otherwise see the algorithm object too.
  // Nor does a lambda with no captures, so neither its call operator's
  // result nor its conversion to a function pointer can point into it.
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
      MD && MD->isInstance() && safeCXXElidedLifetimeBound(FD) &&
      !(MD->getOverloadedOperator() == OO_Call &&
        isInStlNamespace(MD->getParent()) &&
        MD->getParent()->hasDefinition() && MD->getParent()->isEmpty()) &&
      !(MD->getParent()->isLambda() && MD->getParent()->capture_size() == 0))
    return true;
  return isNormalAssignmentOperator(FD);
}

bool hasLibraryLifetimeFields(const CXXRecordDecl *RD) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(RD);
  if (!CTSD || !CTSD->getASTContext().getLangOpts().SafeCXX ||
      !isInStlNamespace(CTSD))
    return false;
  const auto *Params = CTSD->getSpecializedTemplate()
                           ->getTemplatedDecl()
                           ->getAttr<LifetimeParamsAttr>();
  if (!Params || CTSD->getTemplateArgs().size() != Params->params_size())
    return false;
  bool Views = false;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
    if (A.getKind() != TemplateArgument::Type || A.getAsType()->isDependentType())
      return false;
    QualType T = A.getAsType();
    if (T->isScalarType() && !containsSafeCXXBorrow(T))
      continue;
    if (T->isReferenceType() || !isSafeCXXElementView(T) ||
        isSafeCXXAllocatorView(T) || !isSafeCXXReadOnlyView(T))
      return false;
    Views = true;
  }
  return Views;
}

bool isSafeCXXViewClass(const CXXRecordDecl *RD) {
  if (!RD || !RD->getASTContext().getLangOpts().SafeCXX)
    return false;
  return isInStlNamespace(RD) ? hasLibraryLifetimeFields(RD)
                              : RD->hasAttr<PointerAttr>();
}

static bool isSafeCXXSuppressAttr(const Attr *A);

bool isSafeCXXTrustedClass(const CXXRecordDecl *RD) {
  if (!RD || !RD->getASTContext().getLangOpts().SafeCXX || RD->isLambda() ||
      isInStlNamespace(RD))
    return false;
  // The class, a class around it, or the template it was made from (before
  // or after the specialization is complete) is marked.
  for (const auto *C = RD; C;
       C = dyn_cast<CXXRecordDecl>(C->getDeclContext())) {
    if (llvm::any_of(C->attrs(), isSafeCXXSuppressAttr))
      return true;
    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(C);
        CTSD && CTSD->getSpecializationKind() != TSK_ExplicitSpecialization &&
        llvm::any_of(
            CTSD->getSpecializedTemplate()->getTemplatedDecl()->attrs(),
            isSafeCXXSuppressAttr))
      return true;
  }
  return false;
}

const CXXRecordDecl *getSafeCXXTrustedClassOf(const FunctionDecl *FD) {
  if (!FD)
    return nullptr;
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      MD && isSafeCXXTrustedClass(MD->getParent()))
    return MD->getParent();
  // A friend defined inside the class is part of its code.
  if (FD->getFriendObjectKind() != Decl::FOK_None)
    if (const auto *RD = dyn_cast<CXXRecordDecl>(FD->getLexicalDeclContext());
        RD && isSafeCXXTrustedClass(RD))
      return RD;
  return nullptr;
}

// The std containers that may hold views, and std::span, which views them.
// A map or set is not one: its lookups hash or compare elements through user
// code the checker does not follow. A list is not one either: nothing needs
// it, and its iterators outlive insertion. An unexpected holds one error, as
// an optional holds one value (expected, two arguments, is handled apart).
static bool isSafeCXXViewContainerName(StringRef N) {
  return N == "optional" || N == "unexpected" || N == "vector" ||
         N == "array" || N == "deque" ||
         N == "span";
}

bool isSafeCXXElementView(QualType T) {
  T = T.getNonReferenceType().getCanonicalType().getUnqualifiedType();
  const auto *RD = T->getAsCXXRecordDecl();
  return RD && RD->getASTContext().getLangOpts().SafeCXX &&
         isGslPointerType(T) && !isLibraryIteratorType(T) &&
         getSafeCXXContainedView(T).isNull();
}

bool isSafeCXXAllocatorView(QualType T) {
  if (T.isNull())
    return false;
  T = T.getNonReferenceType().getCanonicalType();
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!CTSD || !CTSD->getASTContext().getLangOpts().SafeCXX ||
      !isInStd(CTSD) || !isGslPointerType(T))
    return false;
  // An allocator (it has allocate) that the library's notes call a view.
  const CXXRecordDecl *Pattern =
      CTSD->getSpecializedTemplate()->getTemplatedDecl();
  return !Pattern->lookup(&Pattern->getASTContext().Idents.get("allocate"))
              .empty();
}

bool isSafeCXXPmrOnlyBorrow(QualType T) {
  if (T.isNull() || T->isReferenceType() || T->isPointerType())
    return false;
  // Only a std::pmr container itself: it rebuilds what enters it on its own
  // resource (assignment, insertion), so a default-resource one stays so.
  // A std::vector or std::optional of them would keep a moved-in arena one.
  return isSafeCXXAllocatorView(getSafeCXXContainedView(T.getCanonicalType()));
}

bool isSafeCXXPmrDefaultField(const FieldDecl *F) {
  return F && !F->hasAttr<LifetimeFieldAttr>() &&
         isSafeCXXPmrOnlyBorrow(F->getType());
}

bool isSameSafeCXXView(QualType A, QualType B) {
  if (A.isNull() || B.isNull())
    return A == B;
  A = A.getCanonicalType().getUnqualifiedType();
  B = B.getCanonicalType().getUnqualifiedType();
  if (A == B)
    return true;
  // Every allocator view of one template points at a memory resource and
  // nothing else, whatever its value type (rebind), so containers nested in
  // one another carry the same view.
  const auto *CA = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      A->getAsCXXRecordDecl());
  const auto *CB = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      B->getAsCXXRecordDecl());
  return CA && CB && isSafeCXXAllocatorView(A) && isSafeCXXAllocatorView(B) &&
         CA->getSpecializedTemplate()->getCanonicalDecl() ==
             CB->getSpecializedTemplate()->getCanonicalDecl();
}

// A std container whose allocator is a view (std::pmr's
// polymorphic_allocator) borrows the memory resource it was built with. The
// resource is fixed at construction: assignment does not propagate this
// allocator, and the elements it builds take the container's resource
// (uses-allocator construction). It is followed as a container of that one
// view, so the container may not outlive its arena. A pmr container of
// pmr containers carries the same view; any other borrowing element (a
// view, a reference) is not followed: the container is refused.
static QualType
getSafeCXXAllocatorContainedView(const ClassTemplateSpecializationDecl *CTSD) {
  QualType Alloc;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
    if (A.getKind() == TemplateArgument::Type &&
        isSafeCXXAllocatorView(A.getAsType()))
      Alloc = A.getAsType().getCanonicalType().getUnqualifiedType();
  if (Alloc.isNull() || !isGslOwnerType(CTSD))
    return {};
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
    if (A.getKind() != TemplateArgument::Type)
      return {};
    QualType T = A.getAsType().getCanonicalType();
    if (isSameSafeCXXView(T, Alloc) || !containsSafeCXXBorrow(T))
      continue;
    // A comparator or hash (std::less<std::pmr::string>) holds no data.
    if (const auto *RD = T->getAsCXXRecordDecl();
        RD && isInStd(RD) && !isGslPointerType(T)) {
      const CXXRecordDecl *P = RD->getTemplateInstantiationPattern();
      if (const auto *CS = dyn_cast<ClassTemplateSpecializationDecl>(RD);
          !P && CS)
        P = CS->getSpecializedTemplate()->getTemplatedDecl();
      if ((RD->hasDefinition() && RD->isEmpty()) ||
          (P && P->hasDefinition() && P->isEmpty()))
        continue;
    }
    // A key or element that is itself such a container, or a comparator or
    // hash of one (std::less<std::pmr::string> holds no data).
    if (T->isReferenceType() || isGslPointerType(T))
      return {};
    QualType Inner = getSafeCXXContainedView(T);
    if (!isSameSafeCXXView(Inner, Alloc))
      return {};
  }
  return Alloc;
}

QualType getSafeCXXContainedView(QualType T) {
  T = T.getCanonicalType();
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!CTSD || !CTSD->getASTContext().getLangOpts().SafeCXX ||
      !CTSD->getIdentifier() || !isInStlNamespace(CTSD) ||
      CTSD->getTemplateArgs().size() == 0 ||
      CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
    return {};
  // A container whose allocator is a view never carries its elements' views
  // as well: one origin cannot hold both shapes.
  if (llvm::any_of(CTSD->getTemplateArgs().asArray(),
                   [](const TemplateArgument &A) {
                     return A.getKind() == TemplateArgument::Type &&
                            isSafeCXXAllocatorView(A.getAsType());
                   }))
    return getSafeCXXAllocatorContainedView(CTSD);
  QualType E = CTSD->getTemplateArgs()[0].getAsType();
  // An expected holds one value or one error: it is a container of a view
  // when exactly one of the two is a view and the other holds no borrow
  // (std::expected<T, std::error_code> borrows the error's category).
  if (CTSD->getName() == "expected") {
    const TemplateArgumentList &Args = CTSD->getTemplateArgs();
    if (Args.size() != 2 || Args[1].getKind() != TemplateArgument::Type)
      return {};
    QualType Err = Args[1].getAsType();
    bool ValView = !E->isVoidType() && isSafeCXXElementView(E);
    bool ErrView = isSafeCXXElementView(Err);
    if (ValView == ErrView)
      return {};
    QualType Other = ValView ? Err : E;
    if (ErrView)
      E = Err;
    if (E->isReferenceType() ||
        (!Other->isVoidType() && containsSafeCXXBorrow(Other)))
      return {};
    return E.getCanonicalType().getUnqualifiedType();
  }
  // A smart pointer to an __unsafe class object holds what the object
  // borrows, like an optional of it.
  bool TrustedOwner =
      (CTSD->getName() == "unique_ptr" || CTSD->getName() == "shared_ptr") &&
      isSafeCXXTrustedClass(E->getAsCXXRecordDecl());
  if (!isSafeCXXViewContainerName(CTSD->getName()) && !TrustedOwner)
    return {};
  // A container of containers of read-only views (vector<vector<string_view>>)
  // borrows whatever any view inside it borrows, at any depth
  // (safe-c-lean/SafeCxx/Nested.lean). A span of rows points at them and
  // carries the same borrows one level in.
  if (!TrustedOwner && !E->isReferenceType() && !isGslPointerType(E))
    if (QualType In = getSafeCXXContainedView(E); !In.isNull() &&
                                                  !isSafeCXXAllocatorView(In) &&
                                                  isSafeCXXReadOnlyView(In))
      return In;
  if (E->isReferenceType() || !isSafeCXXElementView(E))
    return {};
  return E.getCanonicalType().getUnqualifiedType();
}

bool isSafeCXXTrustedOwnerType(QualType T) {
  T = T.getCanonicalType();
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!CTSD || !CTSD->getIdentifier() || !isInStlNamespace(CTSD))
    return false;
  StringRef N = CTSD->getName();
  if (N != "unique_ptr" && N != "vector")
    return false;
  const TemplateArgumentList &Args = CTSD->getTemplateArgs();
  if (Args.size() != 2 || Args[0].getKind() != TemplateArgument::Type ||
      Args[1].getKind() != TemplateArgument::Type)
    return false;
  // Only the library's own deleter or allocator: one of ours could keep a
  // raw pointer to the elements.
  const auto *Policy = Args[1].getAsType()->getAsCXXRecordDecl();
  if (!Policy || !Policy->getIdentifier() || !isInStlNamespace(Policy) ||
      Policy->getName() != (N == "vector" ? "allocator" : "default_delete"))
    return false;
  QualType E = Args[0].getAsType();
  return !E.isVolatileQualified() && !E->isArrayType() &&
         isSafeCXXTrustedClass(E->getAsCXXRecordDecl());
}

bool isSafeCXXViewContainer(QualType T) {
  return !getSafeCXXContainedView(T).isNull() && !isGslPointerType(T);
}

// Elements that are trivially destructible can be written through two views
// without freeing anything. An __unsafe view class is trusted code that
// decides itself what it hands out.
static bool ownsMemory(QualType E) {
  return E->isDependentType() || E->isIncompleteType() ||
         E.isDestructedType() != QualType::DK_none;
}
static bool isWritableOwningView(QualType V, unsigned Depth) {
  // Too deep to follow: assume it can write.
  if (Depth > 8)
    return true;
  if (V->isReferenceType() || V->isPointerType()) {
    QualType E = V->getPointeeType();
    return !E.isConstQualified() && ownsMemory(E);
  }
  V = V.getCanonicalType();
  const auto *RD = V->getAsCXXRecordDecl();
  if (!RD)
    return false;
  if (isInStd(RD)) {
    if (RD->getIdentifier() && RD->getName() == "span") {
      const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      if (!CTSD || CTSD->getTemplateArgs().size() == 0 ||
          CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
        return false;
      QualType E = CTSD->getTemplateArgs()[0].getAsType();
      return !E.isConstQualified() && ownsMemory(E);
    }
    if (isLibraryIteratorType(V)) {
      // Writes through its reference type unless that is const.
      for (const NamedDecl *ND :
           RD->lookup(&RD->getASTContext().Idents.get("reference")))
        if (const auto *TD = dyn_cast<TypedefNameDecl>(ND))
          return isWritableOwningView(TD->getUnderlyingType(), Depth + 1);
      return true;
    }
    // optional<span<Node>>, array<span<Node>, 2>: what they hold.
    if (QualType In = getSafeCXXContainedView(V); !In.isNull())
      return isWritableOwningView(In, Depth + 1);
    // Any other library type that holds a borrow (a pair or tuple of spans)
    // writes through it unless it is known to only read.
    return containsSafeCXXBorrow(V) && !isSafeCXXReadOnlyView(V);
  }
  if (isSafeCXXTrustedClass(RD))
    return false;
  if (!RD->hasDefinition())
    return true;
  const CXXRecordDecl *Def = RD->getDefinition();
  for (const CXXBaseSpecifier &B : Def->bases())
    if (isWritableOwningView(B.getType(), Depth + 1))
      return true;
  for (const FieldDecl *F : Def->fields())
    if (isWritableOwningView(F->getType(), Depth + 1))
      return true;
  return false;
}

bool isSafeCXXWritableOwningView(QualType V) {
  return isWritableOwningView(V, 0);
}

bool holdsSeveralWritableOwningViews(QualType T) {
  T = T.getNonReferenceType().getCanonicalType();
  QualType V = getSafeCXXContainedView(T);
  if (V.isNull())
    return false;
  const auto *RD = T->getAsCXXRecordDecl();
  if (RD->getIdentifier() &&
      llvm::is_contained({"optional", "unique_ptr", "shared_ptr"},
                         RD->getName()))
    return false;
  return isSafeCXXWritableOwningView(V);
}

QualType getSafeCXXIteratorView(QualType T, unsigned Depth) {
  T = T.getCanonicalType();
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!CTSD || !CTSD->getASTContext().getLangOpts().SafeCXX ||
      !isLibraryIteratorType(T))
    return {};
  // No depth bound: the walk follows template arguments, which a type has
  // finitely many of, and a bound that answered "views nothing" dropped the
  // elements' borrows of a deeply wrapped iterator.
  // vector<Token>::iterator is __wrap_iter<Token *>, a deque's names Token
  // and Token *, a reverse_iterator or bounded iterator wraps another one.
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
    if (A.getKind() != TemplateArgument::Type)
      continue;
    QualType AT = A.getAsType();
    if (AT->isPointerType() && isSafeCXXElementView(AT->getPointeeType()))
      return AT->getPointeeType().getCanonicalType().getUnqualifiedType();
    // An iterator over rows (vector<vector<string_view>>) carries what the
    // views inside a row borrow.
    if (AT->isPointerType() && !isGslPointerType(AT->getPointeeType()))
      if (QualType In = getSafeCXXContainedView(AT->getPointeeType());
          !In.isNull() && !isSafeCXXAllocatorView(In))
        return In;
    if (QualType E = getSafeCXXIteratorView(AT, Depth + 1); !E.isNull())
      return E;
  }
  return {};
}

QualType getSafeCXXViewSource(QualType T) {
  if (QualType E = getSafeCXXContainedView(T); !E.isNull())
    return E;
  return getSafeCXXIteratorView(T);
}

QualType getSafeCXXCarriedView(QualType T) {
  for (unsigned Depth = 0; Depth < 4; ++Depth) {
    T = T.getNonReferenceType();
    if (!T->isPointerType())
      break;
    T = T->getPointeeType();
  }
  if (QualType E = getSafeCXXViewSource(T); !E.isNull())
    return E;
  if (isSafeCXXElementView(T))
    return T.getCanonicalType().getUnqualifiedType();
  return {};
}

std::optional<AssignmentOperands> getAssignmentOperands(const Expr *E) {
  if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(E);
      OC && OC->getOperator() == OO_Equal && OC->getNumArgs() == 2)
    return AssignmentOperands{OC->getArg(0), OC->getArg(1), false};
  const auto *MC = dyn_cast<CXXMemberCallExpr>(E);
  const CXXMethodDecl *MD = MC ? MC->getMethodDecl() : nullptr;
  if (!MD || MD->getOverloadedOperator() != OO_Equal || MC->getNumArgs() != 1)
    return std::nullopt;
  const auto *ME = dyn_cast<MemberExpr>(MC->getCallee()->IgnoreParens());
  if (!ME)
    return std::nullopt;
  return AssignmentOperands{MC->getImplicitObjectArgument(), MC->getArg(0),
                            ME->isArrow()};
}

SourceLocation SafeCXXCall::getBeginLoc() const { return Call->getBeginLoc(); }
SourceLocation SafeCXXCall::getExprLoc() const { return Call->getExprLoc(); }

std::optional<SafeCXXCall> getSafeCXXCall(const Stmt *E) {
  if (!E)
    return std::nullopt;
  SafeCXXCall C;
  if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(E)) {
    if (OC->getNumArgs() == 0)
      return std::nullopt;
    C.Call = OC;
    C.Callee = OC->getDirectCallee();
    C.Op = OC->getOperator();
    C.Object = OC->getArg(0);
    for (unsigned I = 1; I < OC->getNumArgs(); ++I)
      C.Args.push_back(OC->getArg(I));
    return C;
  }
  const auto *CE = dyn_cast<CallExpr>(E);
  const FunctionDecl *FD = CE ? CE->getDirectCallee() : nullptr;
  if (!FD || FD->getOverloadedOperator() == OO_None)
    return std::nullopt;
  C.Call = CE;
  C.Callee = FD;
  C.Op = FD->getOverloadedOperator();
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(CE)) {
    const auto *ME = dyn_cast<MemberExpr>(MC->getCallee()->IgnoreParens());
    if (!ME || ME->isArrow() || !MC->getImplicitObjectArgument())
      return std::nullopt;
    C.Object = MC->getImplicitObjectArgument();
    C.Args.append(MC->arg_begin(), MC->arg_end());
    return C;
  }
  // operator==(a, b) called by name: a free operator, operands in order.
  if (isa<CXXMethodDecl>(FD) || CE->getNumArgs() == 0)
    return std::nullopt;
  C.Object = CE->getArg(0);
  for (unsigned I = 1; I < CE->getNumArgs(); ++I)
    C.Args.push_back(CE->getArg(I));
  return C;
}

const CXXConstructorDecl *
getSafeCXXTargetConstructor(const CXXConstructorDecl *C) {
  while (C && C->isInheritingConstructor())
    C = C->getInheritedConstructor().getConstructor();
  return C;
}

const Expr *getSafeCXXWriteTarget(const Expr *E) {
  while (true) {
    E = ignoreStdReferenceCasts(E);
    if (const auto *CE = dyn_cast<ExplicitCastExpr>(E)) {
      const Expr *Sub = CE->getSubExpr();
      QualType To = CE->getTypeAsWritten();
      // Only a reference cast to the same type names the same object; a
      // value cast makes a temporary.
      if (To->isReferenceType() && Sub->isGLValue() &&
          To.getNonReferenceType().getCanonicalType().getUnqualifiedType() ==
              Sub->getType().getCanonicalType().getUnqualifiedType()) {
        E = Sub;
        continue;
      }
      return E;
    }
    // (a, x) is x.
    if (const auto *BO = dyn_cast<BinaryOperator>(E);
        BO && BO->getOpcode() == BO_Comma) {
      E = BO->getRHS();
      continue;
    }
    if (const auto *UO = dyn_cast<UnaryOperator>(E);
        UO && UO->getOpcode() == UO_Deref) {
      const Expr *Sub = UO->getSubExpr()->IgnoreParenImpCasts();
      if (const auto *A = dyn_cast<UnaryOperator>(Sub);
          A && A->getOpcode() == UO_AddrOf) {
        E = A->getSubExpr();
        continue;
      }
      if (const auto *C = dyn_cast<CallExpr>(Sub);
          C && C->getNumArgs() == 1 && C->getDirectCallee() &&
          isInStd(C->getDirectCallee()) &&
          C->getDirectCallee()->getIdentifier() &&
          C->getDirectCallee()->getName() == "addressof") {
        E = C->getArg(0);
        continue;
      }
    }
    return E;
  }
}

bool isSafeCXXOperatorCallThroughPointer(const Expr *E) {
  const auto *MC = dyn_cast<CXXMemberCallExpr>(E);
  const CXXMethodDecl *MD = MC ? MC->getMethodDecl() : nullptr;
  if (!MD || MD->getOverloadedOperator() == OO_None)
    return false;
  const auto *ME = dyn_cast<MemberExpr>(MC->getCallee()->IgnoreParens());
  return ME && ME->isArrow();
}

const Expr *getSafeCXXElementContainer(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  const Expr *Obj = nullptr;
  const FunctionDecl *FD = nullptr;
  if (const auto *MCE = dyn_cast<CXXMemberCallExpr>(E)) {
    Obj = MCE->getImplicitObjectArgument();
    FD = MCE->getMethodDecl();
  } else if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(E);
             OC && OC->getNumArgs() >= 1 &&
             (OC->getOperator() == OO_Star ||
              OC->getOperator() == OO_Subscript)) {
    Obj = OC->getArg(0);
    FD = OC->getDirectCallee();
  }
  if (!Obj || !FD || !E->isGLValue() || !isInStlNamespace(FD))
    return nullptr;
  // An accessor of an internal base is given the container through a cast.
  // An rvalue accessor (*std::move(o)) returns the same element as *o.
  Obj = ignoreStdReferenceCasts(Obj);
  QualType V = getSafeCXXContainedView(Obj->getType());
  if (V.isNull() || !isSafeCXXViewContainer(Obj->getType()) ||
      V != E->getType().getCanonicalType().getUnqualifiedType())
    return nullptr;
  return Obj;
}

const LifetimeParamsAttr *getLifetimeParams(const CXXRecordDecl *RD) {
  if (!RD || (isInStlNamespace(RD) && !hasLibraryLifetimeFields(RD)))
    return nullptr;
  if (const CXXRecordDecl *Def = RD->getDefinition())
    RD = Def;
  if (const auto *A = RD->getAttr<LifetimeParamsAttr>())
    return A;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    return CTSD->getSpecializedTemplate()
        ->getTemplatedDecl()
        ->getAttr<LifetimeParamsAttr>();
  return nullptr;
}

unsigned getNumLifetimeParams(QualType T) {
  const auto *RD = T->getAsCXXRecordDecl();
  if (!isSafeCXXViewClass(RD))
    return 0;
  const LifetimeParamsAttr *A = getLifetimeParams(RD);
  return A ? A->params_size() : 0;
}

std::optional<unsigned> getFieldLifetimeParam(const FieldDecl *FD) {
  // A library class's fields are the ones its parameters are named after.
  if (const auto *RD = FD ? dyn_cast<CXXRecordDecl>(FD->getParent()) : nullptr;
      hasLibraryLifetimeFields(RD)) {
    const LifetimeParamsAttr *P = getLifetimeParams(RD);
    auto *It = llvm::find(P->params(), FD->getIdentifier());
    if (It == P->params_end())
      return std::nullopt;
    return It - P->params_begin();
  }
  const auto *LA = FD ? FD->getAttr<LifetimeFieldAttr>() : nullptr;
  const LifetimeParamsAttr *PA =
      LA ? getLifetimeParams(dyn_cast<CXXRecordDecl>(FD->getParent()))
         : nullptr;
  if (!PA)
    return std::nullopt;
  for (unsigned I = 0; I < PA->params_size(); ++I)
    if (PA->params_begin()[I] == LA->getParam())
      return I;
  return std::nullopt;
}

std::optional<llvm::SmallVector<LifetimeBinding, 4>>
getLifetimeContract(const FunctionDecl *FD) {
  // Outside Safe C++ the contract is accepted but not used.
  if (!FD || !FD->getASTContext().getLangOpts().SafeCXX)
    return std::nullopt;
  // A library class with lifetime fields binds one value per field, in order.
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
      Ctor && hasLibraryLifetimeFields(Ctor->getParent())) {
    // Each value must be one whose borrow is known: the field's own type, or
    // a std class or literal it is made from. A user class's conversion could
    // hand out anything it holds.
    const auto &Types =
        cast<ClassTemplateSpecializationDecl>(Ctor->getParent())
            ->getTemplateArgs();
    if (Ctor->getNumParams() != Types.size())
      return std::nullopt;
    llvm::SmallVector<LifetimeBinding, 4> Fields;
    for (unsigned I = 0; I < Types.size(); ++I) {
      // A plain value is copied, so it borrows nothing.
      if (Types[I].getAsType()->isScalarType())
        continue;
      QualType From = Ctor->getParamDecl(I)->getType().getNonReferenceType();
      const auto *RD = From->getAsCXXRecordDecl();
      if (!isSameSafeCXXView(From, Types[I].getAsType()) && !From->isArrayType() &&
          !(RD && isInStlNamespace(RD)))
        return std::nullopt;
      LifetimeBinding B;
      B.Target = I;
      B.Kind = LifetimeBinding::Param;
      B.Index = I;
      Fields.push_back(B);
    }
    return Fields;
  }
  // Names refer to the parameters of the declaration the contract is written
  // on, which may differ from another declaration's.
  const LifetimeContractAttr *A = nullptr;
  const FunctionDecl *Written = nullptr;
  auto Find = [&](const FunctionDecl *F) {
    for (const FunctionDecl *R : F->redecls())
      if (const auto *X = R->getAttr<LifetimeContractAttr>();
          X && !X->isInherited()) {
        A = X;
        Written = R;
        return true;
      }
    return false;
  };
  if (!Find(FD)) {
    const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
    if (!Pattern || !Find(Pattern))
      return std::nullopt;
  }
  const auto *MD = dyn_cast<CXXMethodDecl>(Written);
  bool Ctor = isa<CXXConstructorDecl>(Written);
  const LifetimeParamsAttr *TargetParams = getLifetimeParams(
      Ctor ? MD->getParent() : Written->getReturnType()->getAsCXXRecordDecl());
  const LifetimeParamsAttr *ClassParams =
      MD && MD->isImplicitObjectMemberFunction() && !Ctor
          ? getLifetimeParams(MD->getParent())
          : nullptr;
  auto IndexIn = [](const LifetimeParamsAttr *P,
                    const IdentifierInfo *II) -> int {
    if (P)
      for (unsigned I = 0; I < P->params_size(); ++I)
        if (P->params_begin()[I] == II)
          return I;
    return -1;
  };
  llvm::SmallVector<LifetimeBinding, 4> Out;
  for (unsigned I = 0; I + 1 < A->bindings_size(); I += 2) {
    const IdentifierInfo *T = A->bindings_begin()[I];
    const IdentifierInfo *S = A->bindings_begin()[I + 1];
    LifetimeBinding B;
    B.Target = T->isStr("return") ? -1 : IndexIn(TargetParams, T);
    if (!T->isStr("return") && B.Target < 0)
      continue;
    if (S->isStr("this")) {
      B.Kind = LifetimeBinding::This;
      B.Index = 0;
    } else if (int C = IndexIn(ClassParams, S); C >= 0) {
      B.Kind = LifetimeBinding::ClassParam;
      B.Index = C;
    } else {
      auto *It = llvm::find_if(Written->parameters(), [&](const ParmVarDecl *P) {
        return P->getIdentifier() == S;
      });
      if (It == Written->param_end())
        continue;
      B.Kind = LifetimeBinding::Param;
      B.Index = It - Written->param_begin();
    }
    Out.push_back(B);
  }
  return Out;
}


bool safeCXXResultBorrowsViewTargets(const FunctionDecl *FD) {
  const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
  // A virtual method's body may live in a class that is not a view class.
  // A callable view's operator() is elided like a free function.
  if (!MD || !MD->isImplicitObjectMemberFunction() || MD->isVirtual() ||
      isa<CXXConstructorDecl>(MD) || MD->getOverloadedOperator() == OO_Call ||
      !isSafeCXXViewClass(MD->getParent()))
    return false;
  QualType R = MD->getReturnType();
  // The first declaration decides, so every caller sees one contract even if
  // only the definition is marked __unsafe.
  // A contract that names lifetime parameters of the class (and not the
  // object itself) hands out what the object borrows under them.
  bool Targets = false;
  if (auto Contract = getLifetimeContract(MD))
    Targets = llvm::any_of(*Contract,
                           [](const LifetimeBinding &B) {
                             return B.Kind == LifetimeBinding::ClassParam;
                           }) &&
              !implicitObjectParamIsLifetimeBound(MD);
  return !R->isReferenceType() && !R->isPointerType() &&
         (safeCXXElidedLifetimeBound(MD) || Targets) &&
         !isSafeCXXUnsafeDecl(MD->getCanonicalDecl());
}

bool isSafeCXXOwnerClass(const CXXRecordDecl *RD) {
  return RD && RD->getASTContext().getLangOpts().SafeCXX &&
         RD->hasAttr<OwnerAttr>() && !isInStlNamespace(RD);
}

bool isSafeCXXSystemOwnerClass(const CXXRecordDecl *RD) {
  return isSafeCXXOwnerClass(RD) &&
         RD->getASTContext().getSourceManager().isInSystemHeader(
             RD->getLocation());
}

static bool isInSafeCXXSystemHeader(const Decl *D) {
  return D->getASTContext().getSourceManager().isInSystemHeader(
      D->getLocation());
}

bool isSafeCXXLibraryClass(const CXXRecordDecl *RD) {
  if (!RD || !RD->getASTContext().getLangOpts().SafeCXX ||
      !isInSafeCXXSystemHeader(RD))
    return false;
  // A lock (a Thread Safety Analysis capability, as on a library's mutex) is
  // a library class too. std's own (libc++ built with thread safety
  // annotations) keeps std's rules.
  bool InStd = isInStlNamespace(RD);
  auto Marked = [InStd](const CXXRecordDecl *C) {
    if (!InStd && C->hasAttr<CapabilityAttr>())
      return true;
    return C->hasAttr<TrustedInterfaceAttr>();
  };
  if (Marked(RD))
    return true;
  // The note is on the class template; a specialization made from it (a
  // partial one too) is the same class.
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD)) {
    if (Marked(CTSD->getSpecializedTemplate()->getTemplatedDecl()))
      return true;
    if (auto *P = llvm::dyn_cast_if_present<
            ClassTemplatePartialSpecializationDecl *>(
            CTSD->getSpecializedTemplateOrPartial()))
      return Marked(P) ||
             Marked(P->getSpecializedTemplate()->getTemplatedDecl());
  }
  return false;
}

bool isSafeCXXLibraryFunction(const FunctionDecl *FD) {
  if (!FD || !FD->getASTContext().getLangOpts().SafeCXX)
    return false;
  for (const FunctionDecl *D :
       {FD, static_cast<const FunctionDecl *>(FD->getCanonicalDecl()),
        static_cast<const FunctionDecl *>(
            FD->getTemplateInstantiationPattern())})
    if (D && D->hasAttr<TrustedInterfaceAttr>())
      return true;
  return false;
}

// A class of a library outside std: the checker does not see what it holds,
// so a value of it may carry borrows (a task whose frame borrows a local).
static bool isSafeCXXOpaqueLibraryClass(QualType T) {
  const auto *RD = T->getAsCXXRecordDecl();
  return RD && !RD->isLambda() && !isInStlNamespace(RD) &&
         isInSafeCXXSystemHeader(RD);
}

// A std template result that names a library class or a borrow-holding type
// among its template arguments (unique_ptr<task>, optional<awaitable>,
// pair<int, task>): it may hold what that class holds.
static bool stdResultMayHoldLibraryBorrow(QualType T, unsigned Depth = 0) {
  if (Depth > 8)
    return false;
  T = T.getNonReferenceType();
  while (T->isPointerType() || T->isArrayType())
    T = T->isPointerType() ? T->getPointeeType()
                           : QualType(T->getPointeeOrArrayElementType(), 0);
  if (isSafeCXXOpaqueLibraryClass(T) || containsSafeCXXBorrow(T))
    return true;
  const auto *CTSD =
      dyn_cast_or_null<ClassTemplateSpecializationDecl>(T->getAsCXXRecordDecl());
  if (!CTSD || !isInStlNamespace(CTSD))
    return false;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
    if (A.getKind() == TemplateArgument::Type &&
        stdResultMayHoldLibraryBorrow(A.getAsType(), Depth + 1))
      return true;
    if (A.getKind() == TemplateArgument::Pack)
      for (const TemplateArgument &P : A.pack_elements())
        if (P.getKind() == TemplateArgument::Type &&
            stdResultMayHoldLibraryBorrow(P.getAsType(), Depth + 1))
          return true;
  }
  return false;
}

static bool isSafeCXXLibraryArgThatMayBorrow(QualType T) {
  return canCarryAnyBorrow(T) || isSafeCXXOpaqueLibraryClass(T);
}

bool safeCXXLibraryCtorMayKeepBorrow(const CXXRecordDecl *RD) {
  if (!RD || !RD->getASTContext().getLangOpts().SafeCXX ||
      !isSafeCXXOpaqueLibraryClass(
          RD->getASTContext().getCanonicalTagType(RD)) ||
      !RD->hasDefinition())
    return false;
  RD = RD->getDefinition();
  for (const Decl *D : RD->decls()) {
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(D)) {
      if (isSafeCXXLibraryDefaultTie(Ctor))
        return true;
    } else if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D)) {
      // A constructor template: any parameter that may be a reference.
      if (const auto *Ctor =
              dyn_cast<CXXConstructorDecl>(FTD->getTemplatedDecl()))
        if (llvm::any_of(Ctor->parameters(), [](const ParmVarDecl *P) {
              QualType T = P->getType();
              return T->isDependentType() ||
                     isSafeCXXLibraryArgThatMayBorrow(T);
            }))
          return true;
    }
  }
  return false;
}

// safe-cxx-std (namespace safe at global scope): written for the checker,
// with its lifetimes stated, like std's summaries.
static bool isInSafeCXXStd(const Decl *D) {
  const NamespaceDecl *Outer = nullptr;
  for (const DeclContext *DC = D->getDeclContext(); DC; DC = DC->getParent())
    if (const auto *NS = dyn_cast<NamespaceDecl>(DC))
      Outer = NS;
  return Outer && Outer->getIdentifier() && Outer->getName() == "safe";
}

bool isSafeCXXLibraryDefaultTie(const FunctionDecl *FD) {
  if (!FD || !FD->getASTContext().getLangOpts().SafeCXX ||
      !isInSafeCXXSystemHeader(FD) || isInStlNamespace(FD) ||
      isInSafeCXXStd(FD) || isSafeCXXCoroutine(FD))
    return false;
  const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
  // A copy or move hands over what the source holds; the analysis flows
  // that itself (see FactsGenerator::VisitCXXConstructExpr).
  if (Ctor && Ctor->isCopyOrMoveConstructor())
    return false;
  QualType R = Ctor ? FD->getASTContext().getCanonicalTagType(Ctor->getParent())
                    : FD->getReturnType();
  // A reference, pointer or view result already borrows under elision
  // (safeCXXElidedLifetimeBound). A view class's constructor has its own rule.
  if (R->isReferenceType() || R->isPointerType() || isGslPointerType(R) ||
      !R->isRecordType() ||
      !(containsSafeCXXBorrow(R) || isSafeCXXOpaqueLibraryClass(R) ||
        stdResultMayHoldLibraryBorrow(R)))
    return false;
  // A promise's get_return_object builds the result from the frame, which
  // the coroutine's own rule ties to its arguments (isSafeCXXCoroutine).
  if (const auto *RD = R->getAsCXXRecordDecl(); RD && !Ctor) {
    if (const CXXRecordDecl *Def = RD->getDefinition()) {
      ASTContext &Ctx = FD->getASTContext();
      for (const NamedDecl *ND :
           Def->lookup(&Ctx.Idents.get("promise_type")))
        if (const auto *TD = dyn_cast<TypeDecl>(ND);
            TD && isa<CXXMethodDecl>(FD) &&
            Ctx.hasSameType(Ctx.getTypeDeclType(TD),
                            Ctx.getCanonicalTagType(
                                cast<CXXMethodDecl>(FD)->getParent())))
          return false;
    }
  }
  // Explicit lifetimes (notes Lifetimebound, [[clang::lifetimebound]],
  // [[clang::lifetimes]]) say exactly what the result borrows.
  FD = getDeclWithMergedLifetimeBoundAttrs(FD);
  if (getLifetimeContract(FD) || getImplicitObjectParamLifetimeBoundAttr(FD) ||
      llvm::any_of(FD->parameters(), [](const ParmVarDecl *P) {
        return P->hasAttr<LifetimeBoundAttr>();
      }))
    return false;
  return llvm::any_of(FD->parameters(), [](const ParmVarDecl *P) {
           return isSafeCXXLibraryArgThatMayBorrow(P->getType());
         }) ||
         (isa<CXXMethodDecl>(FD) && !Ctor &&
          cast<CXXMethodDecl>(FD)->isImplicitObjectMemberFunction());
}

bool paramIsLifetimeBound(const ParmVarDecl &PVD) {
  // Before any contract: a coroutine frame keeps every parameter, whatever a
  // narrower contract says.
  if (const auto *FD = dyn_cast<FunctionDecl>(PVD.getDeclContext());
      FD && isSafeCXXCoroutine(FD) && canCarryAnyBorrow(PVD.getType()))
    return true;
  if (PVD.hasAttr<LifetimeBoundAttr>())
    return true;
  // A [[clang::lifetimes]] contract names exactly the parameters borrowed.
  if (const auto *FD = dyn_cast<FunctionDecl>(PVD.getDeclContext()))
    if (auto Contract = getLifetimeContract(FD))
      return llvm::any_of(*Contract, [&](const LifetimeBinding &B) {
        return B.Kind == LifetimeBinding::Param &&
               B.Index == PVD.getFunctionScopeIndex();
      });
  // Safe C++: a view class ([[gsl::Pointer]]) borrows every reference, view
  // and pointer its constructor is given.
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(PVD.getDeclContext());
      Ctor && isSafeCXXViewClass(Ctor->getParent()) &&
      canCarryBorrow(PVD.getType()))
    return true;
  if (canCarryBorrow(PVD.getType()))
    if (const auto *FD = dyn_cast<FunctionDecl>(PVD.getDeclContext());
        FD && safeCXXElidedLifetimeBound(FD) && !elidedFromThisOnly(FD) &&
        elidedSourceMatches(FD, PVD.getType()))
      return true;
  if (const auto *FD = dyn_cast<FunctionDecl>(PVD.getDeclContext());
      FD && isSafeCXXLibraryDefaultTie(FD) &&
      isSafeCXXLibraryArgThatMayBorrow(PVD.getType()))
    return true;
  return isa<CXXConstructorDecl>(PVD.getDeclContext()) &&
         llvm::any_of(PVD.specific_attrs<LifetimeCaptureByAttr>(),
                      [](const LifetimeCaptureByAttr *A) {
                        return llvm::is_contained(A->params(),
                                                  LifetimeCaptureByAttr::This);
                      });
}

const LifetimeCaptureByAttr *
getCaptureByAttrFromFunctionType(const FunctionDecl *FD) {
  return getImplicitObjectParamAttr<LifetimeCaptureByAttr>(FD);
}

bool capturesInto(const FunctionDecl *FD, const ParmVarDecl *Q,
                  const ParmVarDecl *Target) {
  if (Q == Target || Target->getDeclContext() != FD)
    return false;
  // Attribute indices count the implicit object parameter first (as Sema
  // numbers them: a constructor has one too).
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  int Idx = Target->getFunctionScopeIndex() +
            (MD && MD->isImplicitObjectMemberFunction() ? 1 : 0);
  return llvm::any_of(Q->specific_attrs<LifetimeCaptureByAttr>(),
                      [&](const LifetimeCaptureByAttr *A) {
                        return !A->isImplicit() &&
                               llvm::is_contained(A->params(), Idx);
                      });
}

bool isCaptureByTarget(const FunctionDecl *FD, const ParmVarDecl *Target) {
  return llvm::any_of(FD->parameters(), [&](const ParmVarDecl *Q) {
    return capturesInto(FD, Q, Target);
  });
}

bool isSafeCXXOutParam(const FunctionDecl *FD, const ParmVarDecl *P) {
  if (isCaptureByTarget(FD, P))
    return true;
  QualType T = P->getType();
  if (!T->isLValueReferenceType())
    return false;
  QualType R = T.getNonReferenceType();
  // An __unsafe class takes every borrow a call could lend, and a std::pmr
  // container keeps its resource: neither re-points through the reference.
  if (R.isConstQualified() || isSafeCXXTrustedClass(R->getAsCXXRecordDecl()) ||
      isSafeCXXPmrOnlyBorrow(R))
    return false;
  // Only a checked body is held to the rule; an __unsafe one must say what it
  // stores with lifetime_capture_by.
  if (isSafeCXXUnsafeDecl(FD))
    return false;
  // Only std::span and std::basic_string_view, alone or as the elements of a
  // std container: whatever they are re-sliced to from themselves is bounds
  // checked (subspan traps, substr throws). An iterator, a pointer or a view
  // class of our own can be stepped out of its range.
  auto CheckedView = [](QualType V) {
    const auto *CT = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        V.getCanonicalType()->getAsCXXRecordDecl());
    if (!CT || !isInStd(CT))
      return false;
    StringRef N = CT->getName();
    return N == "span" || N == "basic_string_view";
  };
  QualType U = R.getUnqualifiedType();
  if (CheckedView(U))
    return true;
  if (getSafeCXXBorrowShape(U) != SafeCXXBorrowShape::ViewContainer)
    return false;
  const auto *CT = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      U.getCanonicalType()->getAsCXXRecordDecl());
  return CT && isInStd(CT) && CT->getTemplateArgs().size() > 0 &&
         CT->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
         CheckedView(CT->getTemplateArgs()[0].getAsType());
}

FunctionCallInfo::FunctionCallInfo(const Expr *Call) {
  if (!Call)
    return;

  std::optional<AnyCall> AC = AnyCall::forExpr(ignoreParensAndImpCasts(Call));
  if (!AC)
    return;

  Args = AC->arguments();
  FD = dyn_cast_or_null<FunctionDecl>(AC->getDecl());
}

bool hasObjectArg(const FunctionDecl &FD) {
  const auto *MD = dyn_cast<CXXMethodDecl>(&FD);
  return MD && MD->isInstance() && !isa<CXXConstructorDecl>(MD);
}

bool hasImplicitObjectArg(const FunctionDecl &FD) {
  return hasObjectArg(FD) &&
         cast<CXXMethodDecl>(FD).isImplicitObjectMemberFunction();
}

const ParmVarDecl *getParamForArg(const FunctionDecl &FD, unsigned I) {
  if (hasImplicitObjectArg(FD)) {
    if (I == 0)
      return nullptr;
    --I;
  }
  return I < FD.getNumParams() ? FD.getParamDecl(I) : nullptr;
}

std::optional<LifetimeBoundParamInfo>
getTrackedArgInfo(const FunctionDecl *FD, llvm::ArrayRef<const Expr *> Args,
                  unsigned I) {
  FD = getDeclWithMergedLifetimeBoundAttrs(FD);
  if (!FD || I >= Args.size())
    return std::nullopt;

  if (I == 0 && hasObjectArg(*FD)) {
    const auto *Method = cast<CXXMethodDecl>(FD);
    bool TrackObject =
        implicitObjectParamIsLifetimeBound(Method) ||
        shouldTrackImplicitObjectArg(*Args[0], Method,
                                     /*RunningUnderLifetimeSafety=*/true);
    if (hasImplicitObjectArg(*FD))
      return TrackObject ? std::optional(LifetimeBoundParamInfo(Method))
                         : std::nullopt;
    // An explicit object parameter is reported as the parameter it is.
    if (TrackObject)
      return LifetimeBoundParamInfo(Method->getParamDecl(0));
  }
  if (!hasImplicitObjectArg(*FD)) {
    if (I == 0 && shouldTrackFirstArgument(FD))
      return LifetimeBoundParamInfo(FD->getParamDecl(I));
    if (I == 1 && shouldTrackSecondArgument(FD))
      return LifetimeBoundParamInfo(FD->getParamDecl(I));
  }

  if (const ParmVarDecl *PVD = getParamForArg(*FD, I);
      PVD && paramIsLifetimeBound(*PVD))
    return LifetimeBoundParamInfo(PVD);

  // Safe C++: a view class's constructor borrows the object an lvalue
  // reference parameter names (std::lock_guard(mutex_type&) holds its mutex),
  // whether or not that object is an owner.
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
      Ctor && FD->getASTContext().getLangOpts().SafeCXX &&
      !Ctor->isCopyOrMoveConstructor() &&
      isGslPointerType(
          FD->getASTContext().getCanonicalTagType(Ctor->getParent())))
    if (const ParmVarDecl *PVD = getParamForArg(*FD, I);
        PVD && PVD->getType()->isLValueReferenceType() &&
        !PVD->getType()->getPointeeType()->isPointerType() &&
        !isGslPointerType(PVD->getType()->getPointeeType()))
      return LifetimeBoundParamInfo(PVD);

  return std::nullopt;
}

std::optional<LifetimeBoundParamInfo>
getTrackingInfoForCallArg(const Expr *Call, const Expr *Source) {
  if (!Call || !Source)
    return std::nullopt;

  auto [FD, Args] = FunctionCallInfo(Call);
  if (!FD)
    return std::nullopt;

  for (unsigned I = 0; I < Args.size(); ++I)
    if (ignoreParensAndImpCasts(Args[I]) == ignoreParensAndImpCasts(Source))
      if (std::optional<LifetimeBoundParamInfo> ParamInfo =
              getTrackedArgInfo(FD, Args, I))
        return ParamInfo;

  return std::nullopt;
}

// Whether D is the library's: declared in a system header. Outside Safe C++
// the namespace alone decides, as upstream. In Safe C++ checked code may not
// declare in std or a reserved-name namespace (banPosingAsLibrary refuses
// it), and this keeps a declaration that slipped past that, or an explicit
// specialization written in checked code, from being trusted as the library.
// An implicit instantiation or its members carry the template's location.
static bool isDeclaredByLibrary(const Decl *D) {
  const ASTContext &Ctx = D->getASTContext();
  if (!Ctx.getLangOpts().SafeCXX)
    return true;
  SourceLocation Loc = D->getLocation();
  // Declarations Sema makes itself (std::align_val_t, std::bad_alloc).
  if (Loc.isInvalid())
    return true;
  const SourceManager &SM = Ctx.getSourceManager();
  return SM.isInSystemHeader(SM.getExpansionLoc(Loc));
}

// The one test of library namespaces: std, and with ReservedToo the
// reserved-name namespaces (__gnu_cxx, _V2) some libraries put std's
// iterators in.
static bool isInLibraryNamespace(const Decl *D, bool ReservedToo) {
  for (const DeclContext *DC = D->getDeclContext(); DC; DC = DC->getParent()) {
    if (DC->isStdNamespace())
      return isDeclaredByLibrary(D);
    if (!ReservedToo)
      continue;
    if (const auto *ND = dyn_cast<NamespaceDecl>(DC))
      if (const IdentifierInfo *II = ND->getIdentifier()) {
        StringRef Name = II->getName();
        if (Name.size() >= 2 && Name.front() == '_' &&
            (Name[1] == '_' || isUppercase(Name[1])))
          return isDeclaredByLibrary(D);
      }
  }
  return false;
}

bool isInStlNamespace(const Decl *D) {
  return isInLibraryNamespace(D, /*ReservedToo=*/true);
}

bool isPointerLikeType(QualType QT) {
  return isGslPointerType(QT) || QT->isPointerType() || QT->isNullPtrType();
}

static bool isReferenceOrPointerLikeType(QualType QT) {
  return QT->isReferenceType() || isPointerLikeType(QT);
}

bool shouldTrackImplicitObjectArg(const Expr &ImplicitObjectArgument,
                                  const CXXMethodDecl *Callee,
                                  bool RunningUnderLifetimeSafety) {
  if (!Callee)
    return false;
  // Check both the declaring class and the call-site object: a gsl::Owner
  // may inherit its accessors from a non-Owner base (e.g. libc++ optional).
  const bool IsGslOwnerImplicitObject =
      isGslOwnerType(Callee->getFunctionObjectParameterType()) ||
      (RunningUnderLifetimeSafety &&
       isGslOwnerType(ImplicitObjectArgument.getBestDynamicClassType()));
  if (auto *Conv = dyn_cast<CXXConversionDecl>(Callee))
    if (isGslPointerType(Conv->getConversionType()) && IsGslOwnerImplicitObject)
      return true;
  if (!isGslPointerType(Callee->getFunctionObjectParameterType()) &&
      !IsGslOwnerImplicitObject)
    return false;

  // Begin and end iterators.
  static const llvm::StringSet<> IteratorMembers = {
      "begin", "end", "rbegin", "rend", "cbegin", "cend", "crbegin", "crend"};
  static const llvm::StringSet<> InnerPointerGetters = {
      // Inner pointer getters.
      "c_str", "data", "get"};
  static const llvm::StringSet<> ContainerFindFns = {
      // Map and set types.
      "find", "equal_range", "lower_bound", "upper_bound"};
  // Track dereference operator and transparent functions like begin(), get(),
  // etc. for all GSL pointers. Only do so for lifetime safety analysis and not
  // for Sema's statement-local analysis as it starts to have false-positives.
  if (RunningUnderLifetimeSafety &&
      isGslPointerType(Callee->getFunctionObjectParameterType()) &&
      isReferenceOrPointerLikeType(Callee->getReturnType())) {
    // Propagate origins through GSL pointer arithmetic and dereference
    // operators.
    switch (Callee->getOverloadedOperator()) {
    case OO_Arrow:
    case OO_Star:
    case OO_Plus:
    case OO_Minus:
    case OO_PlusPlus:
    case OO_MinusMinus:
      return true;
    default:
      break;
    }
    if (Callee->getIdentifier() &&
        (IteratorMembers.contains(Callee->getName()) ||
         InnerPointerGetters.contains(Callee->getName())))
      return true;
  }

  if (!isInStlNamespace(Callee->getParent()))
    return false;

  if (isPointerLikeType(Callee->getReturnType())) {
    if (!Callee->getIdentifier())
      // e.g., std::optional<T>::operator->() returns T*.
      return RunningUnderLifetimeSafety
                 ? IsGslOwnerImplicitObject &&
                       Callee->getOverloadedOperator() ==
                           OverloadedOperatorKind::OO_Arrow
                 : false;
    return IteratorMembers.contains(Callee->getName()) ||
           InnerPointerGetters.contains(Callee->getName()) ||
           ContainerFindFns.contains(Callee->getName());
  }
  if (Callee->getReturnType()->isReferenceType()) {
    if (!Callee->getIdentifier()) {
      auto OO = Callee->getOverloadedOperator();
      if (!IsGslOwnerImplicitObject)
        return false;
      return OO == OverloadedOperatorKind::OO_Subscript ||
             OO == OverloadedOperatorKind::OO_Star;
    }
    return llvm::StringSwitch<bool>(Callee->getName())
        .Cases({"front", "back", "at", "top", "value"}, true)
        .Default(false);
  }
  return false;
}

bool shouldTrackFirstArgument(const FunctionDecl *FD) {
  if (!FD->getIdentifier() || FD->getNumParams() < 1)
    return false;
  if (!FD->isInStdNamespace())
    return false;
  // Track std:: algorithm functions that return an iterator whose lifetime is
  // bound to the first argument.
  if (FD->getNumParams() >= 2 && FD->isInStdNamespace() &&
      isGslPointerType(FD->getReturnType())) {
    if (llvm::StringSwitch<bool>(FD->getName())
            .Cases(
                {
                    "find",
                    "find_if",
                    "find_if_not",
                    "find_first_of",
                    "adjacent_find",
                    "search",
                    "find_end",
                    "lower_bound",
                    "upper_bound",
                    "partition_point",
                },
                true)
            .Default(false))
      return true;
  }
  const auto *RD = FD->getParamDecl(0)->getType()->getPointeeCXXRecordDecl();
  if (!RD || !RD->isInStdNamespace())
    return false;
  if (!RD->hasAttr<PointerAttr>() && !RD->hasAttr<OwnerAttr>())
    return false;

  if (FD->getNumParams() != 1)
    return false;

  if (FD->getReturnType()->isPointerType() ||
      isGslPointerType(FD->getReturnType())) {
    return llvm::StringSwitch<bool>(FD->getName())
        .Cases({"begin", "rbegin", "cbegin", "crbegin"}, true)
        .Cases({"end", "rend", "cend", "crend"}, true)
        .Case("data", true)
        .Default(false);
  }
  if (FD->getReturnType()->isReferenceType()) {
    return llvm::StringSwitch<bool>(FD->getName())
        .Cases({"get", "any_cast"}, true)
        .Default(false);
  }
  return false;
}

bool shouldTrackSecondArgument(const FunctionDecl *FD) {
  if (FD->getNumParams() < 2)
    return false;
  const auto *RD = FD->getParamDecl(1)->getType()->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // For free-standing `+`/`-` operators annotated with `gsl::Pointer`, track
  // the second parameter when its type matches the return type.
  return RD->hasAttr<PointerAttr>() &&
         (FD->getOverloadedOperator() == OO_Plus ||
          FD->getOverloadedOperator() == OO_Minus) &&
         ASTContext::hasSameUnqualifiedType(FD->getParamDecl(1)->getType(),
                                            FD->getReturnType()) &&
         !isa<CXXMethodDecl>(FD);
}

template <typename T> static bool isRecordWithAttr(const CXXRecordDecl *RD) {
  if (!RD)
    return false;
  // Generally, if a primary template class declaration is annotated with an
  // attribute, all its specializations generated from template instantiations
  // should inherit the attribute.
  //
  // However, since lifetime analysis occurs during parsing, we may encounter
  // cases where a full definition of the specialization is not required. In
  // such cases, the specialization declaration remains incomplete and lacks the
  // attribute. Therefore, we fall back to checking the primary template class.
  //
  // Note: it is possible for a specialization declaration to have an attribute
  // even if the primary template does not.
  //
  // FIXME: What if the primary template and explicit specialization
  // declarations have conflicting attributes? We should consider diagnosing
  // this scenario.
  bool Result = RD->hasAttr<T>();

  if (auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    Result |= CTSD->getSpecializedTemplate()->getTemplatedDecl()->hasAttr<T>();

  return Result;
}

template <typename T> static bool isRecordWithAttr(QualType Type) {
  return isRecordWithAttr<T>(Type->getAsCXXRecordDecl());
}

bool isGslPointerType(QualType QT) {
  // Safe C++: an __unsafe class is tracked as a view of what it was given.
  // So is std::initializer_list: a copy, a parameter or a library build of one
  // still points at the braced list's backing array.
  if (const auto *RD = QT->getAsCXXRecordDecl();
      RD && RD->getASTContext().getLangOpts().SafeCXX && RD->getIdentifier() &&
      RD->getName() == "initializer_list" && isInStlNamespace(RD))
    return true;
  return isRecordWithAttr<PointerAttr>(QT) ||
         hasLibraryLifetimeFields(QT->getAsCXXRecordDecl()) ||
         isSafeCXXTrustedClass(QT->getAsCXXRecordDecl());
}
bool isGslOwnerType(QualType QT) { return isRecordWithAttr<OwnerAttr>(QT); }
bool isGslOwnerType(const CXXRecordDecl *RD) {
  return isRecordWithAttr<OwnerAttr>(RD);
}

bool isOwnerPtrCtor(const CXXConstructorDecl *Ctor, const ParmVarDecl *PVD) {
  return Ctor && PVD->getType()->isPointerType() &&
         isGslOwnerType(Ctor->getParent());
}

static StringRef getName(const CXXRecordDecl &RD) {
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(&RD))
    return CTSD->getSpecializedTemplate()->getName();
  if (RD.getIdentifier())
    return RD.getName();
  return "";
}

static StringRef getName(const FunctionDecl &FD) {
  if (FD.getIdentifier())
    return FD.getName();
  return "";
}

static bool isStdUniquePtr(const CXXRecordDecl &RD) {
  return RD.isInStdNamespace() && getName(RD) == "unique_ptr";
}

bool isUniquePtrRelease(const CXXMethodDecl &MD) {
  return MD.getIdentifier() && MD.getName() == "release" &&
         MD.getNumParams() == 0 && isStdUniquePtr(*MD.getParent());
}

// A non-const method of a [[gsl::Owner]] class of our own that only hands
// out what is inside, as operator[], begin() and find() do: '__unsafe' or in
// a system header (its author answers for it, as for the rest of its body),
// a borrow of the object ([[clang::lifetimebound]] on this, or elided), and
// a const twin with the same name and parameters. The twin is what tells it
// from push_back or emplace_back, which also return a borrow but change the
// object and have no const version.
static bool hasConstTwin(const CXXMethodDecl &MD) {
  for (const NamedDecl *ND : MD.getParent()->lookup(MD.getDeclName())) {
    const auto *M = dyn_cast<CXXMethodDecl>(ND->getUnderlyingDecl());
    if (const auto *FT = dyn_cast<FunctionTemplateDecl>(ND))
      M = dyn_cast<CXXMethodDecl>(FT->getTemplatedDecl());
    if (!M || M == &MD || !M->isConst() ||
        M->getNumParams() != MD.getNumParams())
      continue;
    bool Same = true;
    for (unsigned I = 0; I < M->getNumParams() && Same; ++I)
      Same = M->getParamDecl(I)->getType().getCanonicalType() ==
             MD.getParamDecl(I)->getType().getCanonicalType();
    if (Same)
      return true;
  }
  return false;
}

static bool isOwnerElementAccessor(const CXXMethodDecl &MD) {
  return isSafeCXXOwnerClass(MD.getParent()) && !MD.isConst() &&
         (isSafeCXXUnsafeDecl(&MD) ||
          isSafeCXXSystemOwnerClass(MD.getParent())) &&
         implicitObjectParamIsLifetimeBound(&MD) &&
         // A range-for loop already trusts begin() and end() not to move the
         // elements: it calls end() while begin()'s iterator is live. A
         // loop written out by hand relies on nothing more.
         (hasConstTwin(MD) || isSafeCXXRangeForAccessor(MD));
}

// What a library's API notes say the method does (SafeCXXEffect), if they say.
static std::optional<SafeCXXEffectAttr::EffectKind>
notedEffect(const CXXMethodDecl &MD) {
  if (const auto *A = MD.getAttr<SafeCXXEffectAttr>())
    return A->getEffect();
  return std::nullopt;
}

// Safe C++ takes a standard library member's effect from its SafeCXXEffect API
// note (safecxx-std.apinotes) and from nothing else: a member with no note
// changes the object and ends every borrow into it. A [[gsl::Owner]] class
// outside std vouches for its own accessors (isOwnerElementAccessor).
bool isSafeCXXElementAccessor(const CXXMethodDecl &MD) {
  if (auto E = notedEffect(MD))
    return *E == SafeCXXEffectAttr::Reads;
  return !isInStlNamespace(MD.getParent()) && isOwnerElementAccessor(MD);
}

bool keepsSafeCXXElementReferences(const CXXMethodDecl &MD) {
  auto E = notedEffect(MD);
  return E && *E == SafeCXXEffectAttr::KeepsElements;
}

bool isSafeCXXElementAddressType(const Type *T) {
  if (!T)
    return false;
  if (T->isReferenceType() || T->isPointerType())
    return true;
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !isInStlNamespace(RD))
    return false;
  StringRef Name = getName(*RD);
  return Name == "span" || Name == "basic_string_view";
}

static bool isSafeCXXSuppressAttr(const Attr *A) {
  if (const auto *SA = dyn_cast<SuppressAttr>(A))
    for (StringRef Id : SA->diagnosticIdentifiers())
      if (Id == "safe-c" || Id == "safe-cxx")
        return true;
  return false;
}

bool isSafeCXXUnsafeDecl(const Decl *D) {
  const Decl *Start = D;
  for (; D; D = dyn_cast_or_null<Decl>(D->getDeclContext())) {
    // Safe C++: __unsafe on a class lets it hold raw pointers and views; its
    // members are still checked unless each is marked itself.
    if (D != Start && isa<CXXRecordDecl>(D) &&
        D->getASTContext().getLangOpts().SafeCXX)
      continue;
    if (llvm::any_of(D->attrs(), isSafeCXXSuppressAttr))
      return true;
    if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
      if (const FunctionDecl *P = FD->getTemplateInstantiationPattern())
        if (llvm::any_of(P->attrs(), isSafeCXXSuppressAttr))
          return true;
      // Safe C++: a function marked __unsafe where it is first declared (a
      // header, a class) is __unsafe in its later definition too. An explicit
      // specialization is its own function: the template's mark, copied onto
      // the declaration the compiler made for it, does not carry over.
      if (FD->getASTContext().getLangOpts().SafeCXX)
        if (const FunctionDecl *First = getSafeCXXFirstWrittenDecl(FD))
          if (llvm::any_of(First->attrs(), isSafeCXXSuppressAttr))
            return true;
    }
  }
  return false;
}

const FunctionDecl *getSafeCXXFirstWrittenDecl(const FunctionDecl *FD) {
  if (FD->getTemplateSpecializationKind() != TSK_ExplicitSpecialization)
    return FD->getCanonicalDecl();
  // The first declaration of an explicit specialization is the one deduction
  // (or the class template's instantiation) made, with the template's
  // attributes; the user's declarations follow it.
  const FunctionDecl *Canon = FD->getCanonicalDecl();
  const FunctionDecl *First = nullptr;
  for (const FunctionDecl *R = FD; R && R != Canon; R = R->getPreviousDecl())
    First = R;
  return First;
}

bool isSafeCXXRangeForAccessor(const CXXMethodDecl &MD) {
  if (!MD.getIdentifier() || (MD.getName() != "begin" && MD.getName() != "end"))
    return false;
  const SourceManager &SM = MD.getASTContext().getSourceManager();
  if (SM.isInSystemHeader(MD.getLocation()) || isSafeCXXUnsafeDecl(&MD))
    return true;
  // The body may not be instantiated yet when the caller is analyzed; the
  // pattern's body says the same for a plain member return.
  const FunctionDecl *Def = MD.getDefinition();
  if (!Def || !Def->hasBody())
    if (const FunctionDecl *P = MD.getTemplateInstantiationPattern())
      Def = P->getDefinition();
  if (!Def || !Def->hasBody())
    return false;
  const auto *Body = dyn_cast<CompoundStmt>(Def->getBody());
  if (!Body || Body->size() != 1)
    return false;
  const auto *Ret = dyn_cast<ReturnStmt>(Body->body_front());
  if (!Ret || !Ret->getRetValue())
    return false;
  auto IsThisField = [](const Expr *E) {
    const auto *ME = dyn_cast<MemberExpr>(E->IgnoreParenImpCasts());
    return ME && isa<FieldDecl>(ME->getMemberDecl()) &&
           isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts());
  };
  const Expr *E = Ret->getRetValue()->IgnoreImplicit()->IgnoreParenImpCasts();
  if (IsThisField(E))
    return true;
  // return v.begin(); with v a standard container member: that accessor does
  // not change v's structure either.
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E))
    if (const CXXMethodDecl *Callee = MC->getMethodDecl())
      return MC->getNumArgs() == 0 && isSafeCXXElementAccessor(*Callee) &&
             IsThisField(MC->getImplicitObjectArgument());
  // Inside a class template a member of the current instantiation can stay
  // dependent in the pattern.
  if (const auto *DME = dyn_cast<CXXDependentScopeMemberExpr>(E))
    return DME->isImplicitAccess() ||
           isa<CXXThisExpr>(DME->getBase()->IgnoreParenImpCasts());
  return false;
}

bool isInvalidationMethod(const CXXMethodDecl &MD) {
  const CXXRecordDecl *RD = MD.getParent();

  // `pop_back` is excluded: it only invalidates references to the removed
  // element, not to other elements.
  static const llvm::StringSet<> Vector = {// Insertion
                                           "insert", "emplace", "emplace_back",
                                           "push_back", "insert_range",
                                           "append_range",
                                           // Removal
                                           "erase", "clear",
                                           // Memory management
                                           "reserve", "resize", "shrink_to_fit",
                                           // Assignment
                                           "assign", "assign_range"};

  // `pop_*` methods are excluded: they only invalidate references to the
  // removed element, not to other elements.
  static const llvm::StringSet<> Deque = {// Insertion
                                          "insert", "emplace", "insert_range",
                                          // Removal
                                          "erase", "clear",
                                          // Memory management
                                          "resize", "shrink_to_fit",
                                          // Assignment
                                          "assign", "assign_range"};

  static const llvm::StringSet<> String = {
      // Insertion
      "insert", "push_back", "append", "replace", "replace_with_range",
      "insert_range", "append_range",
      // Removal
      "pop_back", "erase", "clear",
      // Memory management
      "reserve", "resize", "resize_and_overwrite", "shrink_to_fit",
      // Assignment
      "swap", "assign", "assign_range"};

  // FIXME: Add queue and stack and check for underlying container
  // (e.g. no invalidation for std::list).
  static const llvm::StringSet<> PriorityQueue = {// Insertion
                                                  "push", "emplace",
                                                  "push_range",
                                                  // Removal
                                                  "pop"};

  // `erase` and `extract` are excluded: they only affect the removed element,
  // not to other elements.
  static const llvm::StringSet<> NodeBased = {// Removal
                                              "clear"};

  // For `flat_*` container adaptors, `try_emplace` and `insert_or_assign`
  // only exist on `flat_map`. Listing them here is harmless since the methods
  // won't be found on other types.
  static const llvm::StringSet<> Flat = {// Insertion
                                         "insert", "emplace", "emplace_hint",
                                         "try_emplace", "insert_or_assign",
                                         "insert_range", "merge",
                                         // Removal
                                         "extract", "erase", "clear",
                                         // Assignment
                                         "replace"};

  static const llvm::StringSet<> UniquePtr = {// Reallocation
                                              "reset"};

  const StringRef RecordName = getName(*RD);
  // TODO: Consider caching this lookup by CXXMethodDecl pointer if this
  // StringSwitch becomes a performance bottleneck.
  const llvm::StringSet<> *InvalidatingMethods =
      llvm::StringSwitch<const llvm::StringSet<> *>(RecordName)
          .Case("vector", &Vector)
          .Case("basic_string", &String)
          .Case("deque", &Deque)
          .Case("priority_queue", &PriorityQueue)
          .Cases({"set", "multiset", "map", "multimap", "unordered_set",
                  "unordered_multiset", "unordered_map", "unordered_multimap"},
                 &NodeBased)
          .Cases({"flat_map", "flat_set", "flat_multimap", "flat_multiset"},
                 &Flat)
          .Case("unique_ptr", &UniquePtr)
          .Default(nullptr);

  // Check the record name before the namespace, which walks the DeclContexts.
  if (!InvalidatingMethods || !isInStlNamespace(RD))
    return false;

  // Handle Operators via OverloadedOperatorKind
  OverloadedOperatorKind OO = MD.getOverloadedOperator();
  if (OO != OO_None) {
    switch (OO) {
    case OO_Equal:     // operator= : Always invalidates (Assignment)
    case OO_PlusEqual: // operator+= : Append (String/Vector)
      return true;
    case OO_Subscript: // operator[] : Invalidation only for
                       // `flat_map` (Insert-or-access).
                       // `map` and `unordered_map` are excluded.
      return RecordName == "flat_map";
    default:
      return false;
    }
  }

  if (!MD.getIdentifier())
    return false;

  return InvalidatingMethods->contains(MD.getName());
}

bool destructsFirstArg(const FunctionDecl &FD) {
  if (isa<CXXDestructorDecl>(FD))
    return true;
  return getName(FD) == "destroy_at" && isInStlNamespace(&FD);
}

/// The C library's allocator by name. getBuiltinID() is 0 under -fno-builtin
/// (and for some targets' declarations), which would hide every allocation.
static bool isCLibraryFunction(const FunctionDecl &FD,
                               std::initializer_list<StringRef> Names) {
  return FD.getIdentifier() && FD.isExternC() &&
         FD.getDeclContext()->getRedeclContext()->isTranslationUnit() &&
         llvm::is_contained(Names, FD.getName());
}

bool isAllocatingFunction(const FunctionDecl &FD) {
  if (isCLibraryFunction(FD, {"malloc", "calloc", "realloc", "reallocf",
                              "aligned_alloc"}))
    return true;
  switch (FD.getBuiltinID()) {
  case Builtin::BImalloc:
  case Builtin::BI__builtin_malloc:
  case Builtin::BIcalloc:
  case Builtin::BI__builtin_calloc:
  case Builtin::BIrealloc:
  case Builtin::BI__builtin_realloc:
    return true;
  default:
    break;
  }
  return llvm::any_of(FD.specific_attrs<OwnershipAttr>(),
                      [](const OwnershipAttr *Attr) {
                        return Attr->getOwnKind() == OwnershipAttr::Returns;
                      });
}

bool isFreeingFunction(const FunctionDecl &FD) {
  if (isCLibraryFunction(FD, {"free", "realloc", "reallocf"}))
    return true;
  switch (FD.getBuiltinID()) {
  case Builtin::BIfree:
  case Builtin::BI__builtin_free:
  case Builtin::BIrealloc:
  case Builtin::BI__builtin_realloc:
    return true;
  default:
    break;
  }
  return llvm::any_of(FD.specific_attrs<OwnershipAttr>(),
                      [](const OwnershipAttr *Attr) {
                        return Attr->getOwnKind() == OwnershipAttr::Takes;
                      });
}

bool isStdCallableWrapperType(const CXXRecordDecl *RD) {
  if (!RD)
    return false;
  StringRef Name = getName(*RD);
  return (Name == "function" || Name == "move_only_function") &&
         isInStlNamespace(RD);
}


// The shared definitions: a callable's call targets, and a type that can
// write or reaches memory (see LifetimeAnnotations.h).
// Whether a write through T can reach some place: with Borrow, only a place
// whose type holds a borrow counts, so the write could store a new borrow
// there (re-point a view, fill a container of views). Unknown is a yes.
static bool canWrite(QualType T, QualType Elem,
                     llvm::SmallPtrSetImpl<const Type *> &Seen,
                     bool Borrow = false) {
  if (T.isNull())
    return true;
  if (const auto *PE = T->getAs<PackExpansionType>())
    T = PE->getPattern();
  // A writable place of type P: a write there stores a borrow only if P
  // holds one; otherwise look further in, through P's own views.
  auto Place = [&](QualType P) {
    if (!Borrow)
      return true;
    if (P->isDependentType())
      return true;
    return containsSafeCXXBorrow(P) ||
           canWrite(P.getUnqualifiedType(), QualType(), Seen, Borrow);
  };
  if (T->isReferenceType()) {
    QualType R = T.getNonReferenceType();
    if (R->isDependentType() && !Elem.isNull() && !R.isConstQualified())
      return Place(Elem.getNonReferenceType());
    if (!R.isConstQualified() && !R->isDependentType())
      return Place(R);
    if (!R.isConstQualified())
      return true;
    T = R;
  }
  T = T.getUnqualifiedType();
  if (T->isDependentType()) {
    // A generic parameter gets the element the library hands it; with none
    // known it could be anything.
    if (Elem.isNull())
      return true;
    return canWrite(Elem.getNonReferenceType(), QualType(), Seen, Borrow);
  }
  T = T.getCanonicalType();
  if (T->isNullPtrType() || T->isArithmeticType() || T->isEnumeralType() ||
      T->isFunctionType() || T->isFunctionPointerType() ||
      T->isFunctionReferenceType())
    return false;
  if (T->isPointerType() || T->isArrayType()) {
    QualType P = T->isPointerType() ? T->getPointeeType()
                                    : QualType(T->getArrayElementTypeNoTypeQual(), 0);
    if (!P.isConstQualified())
      return Place(P);
    return canWrite(P.getUnqualifiedType(), QualType(), Seen, Borrow);
  }
  if (isPointerLikeType(T) && !isSafeCXXReadOnlyView(T)) {
    if (!Borrow)
      return true;
    // A std view writes its first type argument (span<E>); what any other
    // view writes is not known.
    const auto *CT = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        T->getAsCXXRecordDecl());
    if (!CT || !isInStd(CT) || CT->getTemplateArgs().size() == 0 ||
        CT->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return true;
    QualType E = CT->getTemplateArgs()[0].getAsType();
    if (!E.isConstQualified())
      return Place(E);
    return canWrite(E.getUnqualifiedType(), QualType(), Seen, Borrow);
  }
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return true;
  if (!Seen.insert(T.getTypePtr()).second)
    return false;
  // A std class (optional, pair, tuple, a container, a read-only view) holds
  // what its type arguments say; a const view's element is still looked into.
  if (const auto *CT = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CT && isInStd(CT)) {
    for (const TemplateArgument &A : CT->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          canWrite(A.getAsType(), QualType(), Seen, Borrow))
        return true;
    return false;
  }
  RD = RD->getDefinition();
  if (!RD)
    return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (canWrite(B.getType(), QualType(), Seen, Borrow))
      return true;
  for (const FieldDecl *F : RD->fields())
    if ((F->isMutable() && Place(F->getType())) ||
        canWrite(F->getType(), QualType(), Seen, Borrow))
      return true;
  return false;
}

// Whether a parameter of type T reaches memory the caller has: a reference,
// a pointer, a view, or a class holding one. A value that holds none (a
// number, an owned string) is a copy and cannot overlap anything.
static bool reachesMemory(QualType T, QualType Elem,
                        llvm::SmallPtrSetImpl<const Type *> &Seen) {
  if (T.isNull())
    return true;
  if (const auto *PE = T->getAs<PackExpansionType>())
    T = PE->getPattern();
  if (T->isReferenceType())
    return true;
  T = T.getUnqualifiedType();
  if (T->isDependentType())
    return Elem.isNull() ? true
                         : reachesMemory(Elem.getNonReferenceType(), QualType(),
                                       Seen);
  T = T.getCanonicalType();
  if (T->isNullPtrType() || T->isArithmeticType() || T->isEnumeralType() ||
      T->isFunctionType() || T->isFunctionPointerType())
    return false;
  if (T->isPointerType() || isPointerLikeType(T))
    return true;
  if (T->isArrayType())
    return reachesMemory(QualType(T->getArrayElementTypeNoTypeQual(), 0),
                       QualType(), Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return true;
  if (!Seen.insert(T.getTypePtr()).second)
    return false;
  if (const auto *CT = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CT && isInStd(CT)) {
    for (const TemplateArgument &A : CT->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          reachesMemory(A.getAsType(), QualType(), Seen))
        return true;
    return false;
  }
  RD = RD->getDefinition();
  if (!RD)
    return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (reachesMemory(B.getType(), QualType(), Seen))
      return true;
  for (const FieldDecl *F : RD->fields())
    if (reachesMemory(F->getType(), QualType(), Seen))
      return true;
  return false;
}

void safeCXXFunctionTypeTargets(QualType FT, llvm::SmallVectorImpl<SafeCXXCallTarget> &Out) {
  FT = FT.getCanonicalType();
  if (FT->isPointerType() || FT->isReferenceType())
    FT = FT->getPointeeType();
  if (const auto *FPT = FT->getAs<FunctionProtoType>()) {
    SafeCXXCallTarget T;
    T.Params.append(FPT->param_type_begin(), FPT->param_type_end());
    T.Variadic = FPT->isVariadic();
    Out.push_back(T);
  } else if (FT->isFunctionType() || FT->isDependentType()) {
    Out.push_back({{QualType(), QualType()}, true});
  }
}

static void callTargetsOf(const CXXRecordDecl *RD,
                          llvm::SmallVectorImpl<SafeCXXCallTarget> &Out,
                          llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen) {
  RD = RD ? RD->getDefinition() : nullptr;
  if (!RD || !Seen.insert(RD).second)
    return;
  for (const Decl *D : RD->decls()) {
    if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D))
      D = FTD->getTemplatedDecl();
    if (const auto *MD = dyn_cast<CXXMethodDecl>(D);
        MD && MD->getOverloadedOperator() == OO_Call) {
      SafeCXXCallTarget T;
      for (const ParmVarDecl *P : MD->parameters())
        T.Params.push_back(P->getType());
      T.Variadic = MD->isVariadic();
      T.Decl = MD;
      Out.push_back(T);
    } else if (const auto *CD = dyn_cast<CXXConversionDecl>(D)) {
      QualType CT = CD->getConversionType();
      size_t Before = Out.size();
      if (CT->isDependentType() || CT->isFunctionPointerType() ||
          CT->isFunctionReferenceType() ||
          (CT->isReferenceType() &&
           CT->getPointeeType()->isFunctionPointerType()))
        safeCXXFunctionTypeTargets(CT->isReferenceType() &&
                                CT->getPointeeType()->isFunctionPointerType()
                            ? CT->getPointeeType()
                            : CT,
                        Out);
      for (size_t I = Before; I < Out.size(); ++I)
        Out[I].Decl = CD;
    }
  }
  for (const CXXBaseSpecifier &B : RD->bases())
    callTargetsOf(B.getType()->getAsCXXRecordDecl(), Out, Seen);
}

void safeCXXCallTargets(const CXXRecordDecl *RD,
                        llvm::SmallVectorImpl<SafeCXXCallTarget> &Out) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 4> Seen;
  callTargetsOf(RD, Out, Seen);
}
bool safeCXXTypeCanWrite(QualType T, QualType Elem) {
  llvm::SmallPtrSet<const Type *, 8> Seen;
  return canWrite(T, Elem, Seen);
}
bool safeCXXTypeCanStoreBorrow(QualType T, QualType Elem) {
  llvm::SmallPtrSet<const Type *, 8> Seen;
  return canWrite(T, Elem, Seen, /*Borrow=*/true);
}
bool safeCXXTypeReachesMemory(QualType T, QualType Elem) {
  llvm::SmallPtrSet<const Type *, 8> Seen;
  return reachesMemory(T, Elem, Seen);
}

// A parameter that can write anything reachable inside it: a non-const
// reference, or a view, pointer or class holding a writable borrow at any
// depth (std::span<T> by value, std::optional<std::span<T>>).
static bool signatureWritesArgs(const FunctionProtoType *FPT,
                                QualType Elem = QualType(),
                                bool Borrow = false) {
  return FPT->isVariadic() ||
         llvm::any_of(FPT->getParamTypes(), [&](QualType P) {
           return Borrow ? safeCXXTypeCanStoreBorrow(P, Elem)
                         : safeCXXTypeCanWrite(P, Elem);
         });
}

QualType safeCXXLibraryElementType(ArrayRef<const Expr *> Args) {
  QualType Elem;
  for (const Expr *A : Args) {
    const auto *RD = A->getType().getNonReferenceType()->getAsCXXRecordDecl();
    if (!RD || !RD->hasDefinition())
      continue;
    for (const NamedDecl *ND :
         RD->lookup(&RD->getASTContext().Idents.get("value_type")))
      if (const auto *TD = dyn_cast<TypedefNameDecl>(ND)) {
        QualType E = TD->getUnderlyingType().getCanonicalType();
        if (Elem.isNull())
          Elem = E;
        else if (E != Elem)
          return QualType();
        break;
      }
  }
  return Elem;
}

bool callableMayWriteArgs(QualType T, QualType Elem) {
  T = T.getNonReferenceType();
  if (const auto *PT = T->getAs<PointerType>())
    T = PT->getPointeeType();
  if (const auto *FPT = T->getAs<FunctionProtoType>())
    return signatureWritesArgs(FPT, Elem);
  // std::invoke(pm, obj) calls a non-const member on obj; a data member
  // pointer only reads.
  if (const auto *MPT = T->getAs<MemberPointerType>()) {
    const auto *FPT = MPT->getPointeeType()->getAs<FunctionProtoType>();
    return FPT && (!FPT->getMethodQuals().hasConst() ||
                   signatureWritesArgs(FPT, Elem));
  }
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // std::function<R(Args...)> calls through its signature, whatever it holds.
  if (isStdCallableWrapperType(RD))
    if (const auto *TS = dyn_cast<ClassTemplateSpecializationDecl>(RD);
        TS && TS->getTemplateArgs().size() == 1 &&
        TS->getTemplateArgs()[0].getKind() == TemplateArgument::Type)
      if (const auto *FPT = TS->getTemplateArgs()[0]
                                .getAsType()
                                ->getAs<FunctionProtoType>())
        return signatureWritesArgs(FPT, Elem);
  // Every way to call it ([over.call.object]): each operator() and each
  // conversion to a function pointer or reference, own or inherited.
  llvm::SmallVector<SafeCXXCallTarget, 4> Targets;
  safeCXXCallTargets(RD, Targets);
  return llvm::any_of(Targets, [&](const SafeCXXCallTarget &T) {
    return (T.Variadic && T.Params.empty()) ||
           llvm::any_of(T.Params, [&](QualType P) {
             return safeCXXTypeCanWrite(P, Elem);
           });
  });
}

bool callableMayStoreBorrows(QualType T, QualType Elem) {
  T = T.getNonReferenceType();
  if (const auto *PT = T->getAs<PointerType>())
    T = PT->getPointeeType();
  if (const auto *FPT = T->getAs<FunctionProtoType>())
    return signatureWritesArgs(FPT, Elem, /*Borrow=*/true);
  // std::invoke(pm, obj) calls a non-const member on obj; a data member
  // pointer only reads.
  if (const auto *MPT = T->getAs<MemberPointerType>()) {
    const auto *FPT = MPT->getPointeeType()->getAs<FunctionProtoType>();
    return FPT && (!FPT->getMethodQuals().hasConst() ||
                   signatureWritesArgs(FPT, Elem, /*Borrow=*/true));
  }
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // std::function<R(Args...)> calls through its signature, whatever it holds.
  if (isStdCallableWrapperType(RD))
    if (const auto *TS = dyn_cast<ClassTemplateSpecializationDecl>(RD);
        TS && TS->getTemplateArgs().size() == 1 &&
        TS->getTemplateArgs()[0].getKind() == TemplateArgument::Type)
      if (const auto *FPT = TS->getTemplateArgs()[0]
                                .getAsType()
                                ->getAs<FunctionProtoType>())
        return signatureWritesArgs(FPT, Elem, /*Borrow=*/true);
  // Every way to call it ([over.call.object]): each operator() and each
  // conversion to a function pointer or reference, own or inherited.
  llvm::SmallVector<SafeCXXCallTarget, 4> Targets;
  safeCXXCallTargets(RD, Targets);
  return llvm::any_of(Targets, [&](const SafeCXXCallTarget &T) {
    return (T.Variadic && T.Params.empty()) ||
           llvm::any_of(T.Params, [&](QualType P) {
             return safeCXXTypeCanStoreBorrow(P, Elem);
           });
  });
}
bool isSafeCXXLibraryCallable(const FunctionDecl *FD) {
  if (!FD || isInStlNamespace(FD) ||
      FD->getASTContext().getSourceManager().isInSystemHeader(
          FD->getLocation()))
    return false;
  switch (FD->getOverloadedOperator()) {
  case OO_Call:
  case OO_EqualEqual:
  case OO_ExclaimEqual:
  case OO_Less:
  case OO_Greater:
  case OO_LessEqual:
  case OO_GreaterEqual:
  case OO_Spaceship:
    return true;
  default:
    return FD->getIdentifier() && FD->getName() == "swap";
  }
}

bool isStdReferenceCast(const FunctionDecl *FD) {
  if (!FD)
    return false;
  switch (FD->getBuiltinID()) {
  case Builtin::BImove:
  case Builtin::BImove_if_noexcept:
  case Builtin::BIforward:
  case Builtin::BIforward_like:
  case Builtin::BIas_const:
    return true;
  default:
    return false;
  }
}

const Expr *ignoreStdReferenceCasts(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  while (const auto *CE = dyn_cast<CallExpr>(E)) {
    if (CE->getNumArgs() != 1 || !isStdReferenceCast(CE->getDirectCallee()))
      break;
    E = CE->getArg(0)->IgnoreParenImpCasts();
  }
  return E;
}

const Expr *ignoreParensAndImpCasts(const Expr *E) {
  return IgnoreExprNodes(E, IgnoreParensSingleStep,
                         IgnoreImplicitCastsSingleStep);
}

bool isInStd(const Decl *D) {
  return isInLibraryNamespace(D, /*ReservedToo=*/false);
}

StringRef getSafeCXXStdRecordName(const CXXRecordDecl *RD) {
  return RD && isInStd(RD) && RD->getIdentifier() ? RD->getName()
                                                  : StringRef();
}

StringRef getLibraryCallName(const FunctionDecl *FD) {
  if (FD->getIdentifier())
    return FD->getName();
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (!MD || MD->getOverloadedOperator() != OO_Call ||
      !isInStd(MD->getParent()))
    return {};
  // The standard names the object (std::ranges::sort), not its class. Each
  // library names the class after the object (libc++ __sort or __sort::__fn,
  // libstdc++ __sort_fn, MSVC _Sort_fn), so a guess taken from the class or
  // its namespace is kept only if it names an object of this class.
  const CXXRecordDecl *RD = MD->getParent();
  auto Guess = [](StringRef N) {
    N = N.ltrim('_');
    if (N.ends_with_insensitive("_fn"))
      N = N.drop_back(3);
    return N.lower();
  };
  llvm::SmallVector<std::string, 2> Guesses;
  if (RD->getIdentifier())
    Guesses.push_back(Guess(RD->getName()));
  if (const auto *NS = dyn_cast<NamespaceDecl>(RD->getDeclContext());
      NS && NS->getIdentifier())
    Guesses.push_back(Guess(NS->getName()));
  IdentifierTable &Idents = FD->getASTContext().Idents;
  for (const std::string &G : Guesses) {
    if (G.empty() || G == "fn")
      continue;
    const IdentifierInfo *II = &Idents.get(G);
    for (const DeclContext *DC = RD->getDeclContext(); DC;
         DC = DC->getParent()) {
      if (!DC->isNamespace())
        continue;
      for (const NamedDecl *ND : DC->lookup(II))
        if (const auto *VD = dyn_cast<VarDecl>(ND)) {
          const auto *VR = VD->getType()->getAsCXXRecordDecl();
          if (VR && VR->getCanonicalDecl() == RD->getCanonicalDecl())
            return VD->getName();
        }
      if (DC->isStdNamespace())
        break;
    }
  }
  return {};
}

bool isLibraryIteratorType(QualType T) {
  const auto *RD = T.getNonReferenceType()->getAsCXXRecordDecl();
  if (!RD || !RD->getIdentifier())
    return false;
  // A directory iterator owns its state (a shared_ptr to the open directory)
  // and borrows nothing: it is an input range, not a position in a container.
  // Safe C++ allows it only as a range-for range (SemaSafeCXX).
  if (RD->getName() == "directory_iterator" ||
      RD->getName() == "recursive_directory_iterator")
    return false;
  // The standard's iterator classes are named ...iterator; so is every
  // library's own iterator class in std (vector's, map's, list's).
  if (isInStd(RD) && RD->getName().contains("iter"))
    return true;
  // A container's iterator may live outside std (libstdc++ declares
  // vector<T>::iterator as __gnu_cxx::__normal_iterator<T *, vector<T>>):
  // such a class is the iterator of the std class it is specialized on.
  const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
  if (!CTSD)
    return false;
  IdentifierTable &Idents = RD->getASTContext().Idents;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
    if (A.getKind() != TemplateArgument::Type)
      continue;
    const auto *C = A.getAsType()->getAsCXXRecordDecl();
    if (!C || !C->hasDefinition() || !isInStd(C))
      continue;
    for (StringRef M : {"iterator", "const_iterator"})
      for (const NamedDecl *ND : C->lookup(&Idents.get(M)))
        if (const auto *TD = dyn_cast<TypedefNameDecl>(ND)) {
          const auto *IR = TD->getUnderlyingType()->getAsCXXRecordDecl();
          if (IR && IR->getCanonicalDecl() == RD->getCanonicalDecl())
            return true;
        }
  }
  return false;
}

// A class with a member of this name, in itself or a base. Past the depth
// bound it is taken to have it: an iterator not seen as one gets no role.
static bool hasMemberNamed(const CXXRecordDecl *RD, DeclarationName N,
                           unsigned Depth = 0) {
  if (Depth > 16)
    return true;
  if (!RD || !RD->hasDefinition())
    return false;
  if (!RD->lookup(N).empty())
    return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (hasMemberNamed(B.getType()->getAsCXXRecordDecl(), N, Depth + 1))
      return true;
  return false;
}

// A type that meets the standard's iterator requirements as far as its
// declaration shows: a pointer, or a class with the iterator typedefs or with
// *it and ++it. A value (an accumulator's std::string) is not one.
static bool isIteratorLike(QualType T) {
  T = T.getNonReferenceType();
  if (T->isPointerType())
    return !T->isFunctionPointerType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || RD->isLambda() || !RD->hasDefinition())
    return false;
  if (isLibraryIteratorType(T))
    return true;
  ASTContext &Ctx = RD->getASTContext();
  if (hasMemberNamed(RD, &Ctx.Idents.get("iterator_category")) ||
      hasMemberNamed(RD, &Ctx.Idents.get("iterator_concept")))
    return true;
  return hasMemberNamed(RD, Ctx.DeclarationNames.getCXXOperatorName(OO_Star)) &&
         hasMemberNamed(RD,
                        Ctx.DeclarationNames.getCXXOperatorName(OO_PlusPlus));
}

// The standard declares every projection as `class Proj = identity`.
static bool isProjectionParam(const TemplateTypeParmDecl *TP) {
  if (!TP || !TP->hasDefaultArgument())
    return false;
  const TemplateArgument &A = TP->getDefaultArgument().getArgument();
  if (A.getKind() != TemplateArgument::Type)
    return false;
  const auto *RD = A.getAsType()->getAsCXXRecordDecl();
  return RD && RD->getIdentifier() && RD->getName() == "identity" &&
         isInStd(RD);
}

// For a ranges algorithm's `sentinel_for<I> S`, the index of I.
static std::optional<unsigned>
sentinelIteratorIndex(const TemplateTypeParmDecl *TP) {
  const TypeConstraint *TC = TP ? TP->getTypeConstraint() : nullptr;
  const TemplateDecl *CD =
      TC ? TC->getNamedConcept().getAsTemplateDecl() : nullptr;
  if (!CD || !CD->getIdentifier())
    return std::nullopt;
  StringRef C = CD->getName();
  const ASTTemplateArgumentListInfo *Args = TC->getTemplateArgsAsWritten();
  if ((C != "sentinel_for" && C != "sized_sentinel_for") || !Args ||
      Args->NumTemplateArgs < 1)
    return std::nullopt;
  const TemplateArgument &A = Args->arguments()[0].getArgument();
  if (A.getKind() != TemplateArgument::Type)
    return std::nullopt;
  if (const auto *I = A.getAsType()->getAs<TemplateTypeParmType>();
      I && I->getDepth() == TP->getDepth())
    return I->getIndex();
  return std::nullopt;
}

// The `pos` parameters of std::string's and std::string_view's members, by
// position in the standard's signatures ([basic.string], [string.view]).
// Any other size_type there is a count (n, n1, n2).
static void markStringPositions(const CXXMethodDecl *MD,
                                llvm::MutableArrayRef<LibraryParam> Roles) {
  const CXXRecordDecl *RD = MD->getParent();
  if (!RD->getIdentifier() || !isInStd(RD) ||
      (RD->getName() != "basic_string" && RD->getName() != "basic_string_view"))
    return;
  unsigned N = MD->getNumParams();
  auto IsSize = [&](unsigned I) {
    QualType T = I < N ? MD->getParamDecl(I)->getType() : QualType();
    return !T.isNull() && T->isIntegerType() && !T->isAnyCharacterType();
  };
  auto IsPointer = [&](unsigned I) {
    return I < N && MD->getParamDecl(I)->getType()->isPointerType();
  };
  auto Mark = [&](unsigned I) {
    if (IsSize(I))
      Roles[I].Role = LibraryParamRole::StringPosition;
  };
  StringRef M;
  if (isa<CXXConstructorDecl>(MD))
    M = "basic_string";
  else if (MD->getIdentifier())
    M = MD->getName();
  else if (MD->getOverloadedOperator() == OO_Subscript)
    M = "at";
  if (M.starts_with("find") || M == "rfind") {
    // find(str, pos), find(s, pos, n)
    Mark(1);
  } else if (M == "copy") {
    // copy(s, n, pos)
    Mark(2);
  } else if (M == "basic_string" || M == "assign" || M == "append") {
    // (str, pos, n); after a pointer (s, n) it is a count.
    if (N >= 2 && !IsPointer(0) && !IsSize(0))
      Mark(1);
  } else if (M == "insert") {
    // insert(pos, ...), insert(pos1, str, pos2, n)
    Mark(0);
    if (N == 4 && !IsPointer(1))
      Mark(2);
  } else if (M == "replace" || M == "compare") {
    // (pos1, n1, ...), (pos1, n1, str, pos2, n2)
    Mark(0);
    if (N == 5 && !IsPointer(2))
      Mark(3);
  } else if (M == "erase" || M == "substr" || M == "at") {
    Mark(0);
  }
}

// Library algorithms with output iterators ([algorithms], [numeric.ops],
// [specialized.algorithms], [format.functions], [re.alg.replace]): how many
// of the iterators given alone, not as a first, last pair, are outputs,
// counted from the end. partition_copy writes two (out_true, out_false);
// partial_sort_copy (-1) writes a range (result_first, result_last).
static int outputIteratorCount(StringRef Name) {
  static const llvm::StringMap<int> Outputs = {{"copy", 1},
                                               {"copy_n", 1},
                                               {"copy_if", 1},
                                               {"copy_backward", 1},
                                               {"move", 1},
                                               {"move_backward", 1},
                                               {"transform", 1},
                                               {"replace_copy", 1},
                                               {"replace_copy_if", 1},
                                               {"remove_copy", 1},
                                               {"remove_copy_if", 1},
                                               {"unique_copy", 1},
                                               {"reverse_copy", 1},
                                               {"rotate_copy", 1},
                                               {"partition_copy", 2},
                                               {"partial_sort_copy", -1},
                                               {"merge", 1},
                                               {"set_union", 1},
                                               {"set_intersection", 1},
                                               {"set_difference", 1},
                                               {"set_symmetric_difference", 1},
                                               {"partial_sum", 1},
                                               {"adjacent_difference", 1},
                                               {"exclusive_scan", 1},
                                               {"inclusive_scan", 1},
                                               {"transform_exclusive_scan", 1},
                                               {"transform_inclusive_scan", 1},
                                               {"sample", 1},
                                               {"uninitialized_copy", 1},
                                               {"uninitialized_copy_n", 1},
                                               {"uninitialized_move", 1},
                                               {"uninitialized_move_n", 1},
                                               {"format_to", 1},
                                               {"format_to_n", 1},
                                               {"vformat_to", 1},
                                               {"regex_replace", 1}};
  auto It = Outputs.find(Name);
  return It == Outputs.end() ? 0 : It->second;
}

llvm::SmallVector<LibraryParam, 8>
getLibraryParamRoles(const FunctionDecl *FD) {
  llvm::SmallVector<LibraryParam, 8> Roles(FD->getNumParams());
  if (!isInStd(FD))
    return Roles;
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (MD)
    markStringPositions(MD, Roles);
  StringRef Name = getLibraryCallName(FD);
  // erase(first, last) is the one member given a range of the container's
  // own iterators.
  if (MD && Name == "erase" && FD->getNumParams() == 2 &&
      isLibraryIteratorType(FD->getParamDecl(0)->getType()) &&
      isLibraryIteratorType(FD->getParamDecl(1)->getType())) {
    Roles[0].Role = LibraryParamRole::RangeBegin;
    Roles[1].Role = LibraryParamRole::RangeEnd;
    return Roles;
  }
  const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
  if (!Pattern)
    Pattern = FD;
  const FunctionTemplateDecl *FTD = Pattern->getDescribedFunctionTemplate();
  if (!FTD)
    return Roles;
  unsigned Depth = FTD->getTemplateParameters()->getDepth();
  // The standard takes an iterator by value as a template parameter of the
  // algorithm (InputIterator first). Parameters of one template parameter
  // (first, last), or an iterator and its sentinel (I first, S last), are
  // the ends of one range. Parameters line up with the pattern's until a
  // parameter pack.
  unsigned N = std::min(FD->getNumParams(), Pattern->getNumParams());
  llvm::SmallVector<std::optional<unsigned>, 8> Group(N);
  for (unsigned I = 0; I < N; ++I) {
    const ParmVarDecl *PP = Pattern->getParamDecl(I);
    if (PP->isParameterPack())
      break;
    QualType PT = PP->getType();
    const auto *TT = PT->getAs<TemplateTypeParmType>();
    if (PT->isReferenceType() || !TT || TT->getDepth() != Depth)
      continue;
    if (isProjectionParam(TT->getDecl())) {
      Roles[I].Role = LibraryParamRole::Projection;
      continue;
    }
    QualType AT = FD->getParamDecl(I)->getType();
    if (AT->isArithmeticType() || AT->isEnumeralType() || AT->isNullPtrType() ||
        AT->isFunctionPointerType() || AT->isMemberPointerType())
      continue;
    Group[I] = sentinelIteratorIndex(TT->getDecl()).value_or(TT->getIndex());
  }
  // std::ranges::next(i, bound) and prev(i, n, bound) stop at a bound; it
  // is not the end of a range that starts at i.
  bool Bound = Name == "next" || Name == "prev";
  int Outputs = outputIteratorCount(Name);
  unsigned Pairs = 0;
  std::optional<unsigned> FirstPair;
  llvm::SmallVector<unsigned, 4> Alone;
  for (unsigned I = 0; I < N; ++I) {
    if (!Group[I])
      continue;
    unsigned Last = I;
    bool Seen = false;
    for (unsigned J = 0; J < N; ++J)
      if (Group[J] == Group[I]) {
        Seen |= J < I;
        Last = J;
      }
    // (first, middle, last): middle has no role.
    if (Seen)
      continue;
    if (Last == I || Bound) {
      if (isIteratorLike(FD->getParamDecl(I)->getType()))
        Alone.push_back(I);
      continue;
    }
    // partial_sort_copy writes its second range.
    if (Outputs < 0 && Pairs > 0) {
      Roles[I].Role = Roles[Last].Role = LibraryParamRole::Output;
      continue;
    }
    if (!FirstPair)
      FirstPair = I;
    Roles[I] = {LibraryParamRole::RangeBegin, Pairs};
    Roles[Last] = {LibraryParamRole::RangeEnd, Pairs};
    ++Pairs;
  }
  // An iterator alone after a range is an output or the start of a second
  // range (equal(first1, last1, first2)); before any range it starts a
  // counted one (copy_n(first, n, result)).
  for (unsigned K = 0; K < Alone.size(); ++K) {
    unsigned I = Alone[K];
    if (Outputs > 0 && K + Outputs >= Alone.size())
      Roles[I].Role = LibraryParamRole::Output;
    else if (FirstPair && I > *FirstPair)
      Roles[I] = {LibraryParamRole::RangeBegin, Pairs};
  }
  return Roles;
}

// X.begin() or X.end() on a variable X, as written (a copy of the iterator
// may wrap it).
static const VarDecl *containerCallBase(const Expr *E, StringRef Method) {
  if (!E)
    return nullptr;
  E = E->IgnoreImplicit();
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
      CE && CE->getNumArgs() == 1)
    E = CE->getArg(0)->IgnoreImplicit();
  const auto *MC = dyn_cast<CXXMemberCallExpr>(E);
  const CXXMethodDecl *MD = MC ? MC->getMethodDecl() : nullptr;
  if (!MD || !MD->getIdentifier() || MD->getName() != Method)
    return nullptr;
  const auto *DRE =
      dyn_cast<DeclRefExpr>(MC->getImplicitObjectArgument()->IgnoreParens());
  return DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
}

bool isInPlaceTransform(const FunctionDecl *FD,
                        ArrayRef<const Expr *> ParamArgs) {
  if (!isInStd(FD) || getLibraryCallName(FD) != "transform")
    return false;
  llvm::SmallVector<LibraryParam, 8> Roles = getLibraryParamRoles(FD);
  int Out = -1;
  llvm::SmallVector<unsigned, 2> Begins, Ends;
  for (unsigned I = 0; I < Roles.size(); ++I)
    switch (Roles[I].Role) {
    case LibraryParamRole::Output:
      if (Out >= 0)
        return false;
      Out = I;
      break;
    case LibraryParamRole::RangeBegin:
      Begins.push_back(I);
      break;
    case LibraryParamRole::RangeEnd:
      Ends.push_back(I);
      break;
    default:
      break;
    }
  if (Out < 0 || (unsigned)Out >= ParamArgs.size())
    return false;
  const VarDecl *X = containerCallBase(ParamArgs[Out], "begin");
  if (!X)
    return false;
  // Elements are assigned in place; the container's own begin() and end()
  // bound the loop, so a container whose iterators the library knows.
  const auto *RD = X->getType().getNonReferenceType()->getAsCXXRecordDecl();
  if (!RD || !isInStd(RD) || !RD->getIdentifier() ||
      !llvm::is_contained({"basic_string", "vector", "array", "deque"},
                          RD->getName()))
    return false;
  // transform(X.begin(), X.end(), X.begin(), op): one input range.
  if (Begins.size() == 1 && Ends.size() == 1 && Begins[0] == 0 &&
      Ends[0] == 1 && Out == 2)
    return containerCallBase(ParamArgs[0], "begin") == X &&
           containerCallBase(ParamArgs[1], "end") == X;
  // ranges::transform(X, X.begin(), op): the range is the first parameter.
  if (Begins.empty() && Ends.empty() && Out == 1 && ParamArgs[0])
    if (const auto *DRE =
            dyn_cast<DeclRefExpr>(ParamArgs[0]->IgnoreParenImpCasts()))
      return DRE->getDecl() == X;
  return false;
}

bool isSafeCXXOwnerPrivateBase(const CXXRecordDecl *RD,
                               const CXXBaseSpecifier &B) {
  if (!isSafeCXXOwnerClass(RD) ||
      !RD->getASTContext().getSourceManager().isInSystemHeader(
          RD->getLocation()))
    return false;
  return B.getAccessSpecifier() == AS_private ||
         (B.getAccessSpecifier() == AS_protected && RD->hasAttr<FinalAttr>());
}

static StringRef stdRecordName(QualType T) {
  return getSafeCXXStdRecordName(T.getNonReferenceType()->getAsCXXRecordDecl());
}

bool isSafeCXXImmutableView(QualType T) {
  T = T.getCanonicalType();
  if (QualType E = getSafeCXXContainedView(T); !E.isNull())
    T = E;
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !isInStd(RD) || !isGslPointerType(T))
    return false;
  // Trusted only from the library's notes, as SafeCXXOwns is.
  llvm::SmallVector<const CXXRecordDecl *, 3> Candidates = {RD};
  if (const CXXRecordDecl *P = RD->getTemplateInstantiationPattern())
    Candidates.push_back(P);
  for (const CXXRecordDecl *C : Candidates)
    for (const CXXRecordDecl *D = C->getMostRecentDecl(); D;
         D = D->getPreviousDecl())
      if (const auto *A = D->getAttr<SafeCXXImmutableViewAttr>();
          A && A->isImplicit() &&
          D->getASTContext().getSourceManager().isInSystemHeader(
              D->getLocation()))
        return true;
  return false;
}

std::optional<bool> getSafeCXXOwnsNote(const CXXRecordDecl *RD) {
  // Trusted only for a library class, as the effect notes are.
  auto From = [](const CXXRecordDecl *D) -> std::optional<bool> {
    const auto *A = D ? D->getAttr<SafeCXXOwnsAttr>() : nullptr;
    if (A && A->isImplicit() &&
        D->getASTContext().getSourceManager().isInSystemHeader(
            D->getLocation()))
      return A->getOwns();
    return std::nullopt;
  };
  if (!RD || !isInStd(RD))
    return std::nullopt;
  llvm::SmallVector<const CXXRecordDecl *, 4> Candidates = {RD};
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    Candidates.push_back(CTSD->getSpecializedTemplate()->getTemplatedDecl());
  if (const CXXRecordDecl *P = RD->getTemplateInstantiationPattern())
    Candidates.push_back(P);
  // The note may sit on any declaration: libc++ declares a class template
  // first in a forward header, and a specialization not yet instantiated
  // names that declaration.
  for (const CXXRecordDecl *C : Candidates)
    for (const CXXRecordDecl *D = C->getMostRecentDecl(); D;
         D = D->getPreviousDecl())
      if (auto O = From(D))
        return O;
  return std::nullopt;
}

// The std classes Safe C++ knows hold a borrow by what they are, before any
// note: a view, an iterator, a reference proxy, a non-owning callable.
static bool isKnownStdBorrower(QualType T, StringRef N) {
  if (isGslPointerType(T))
    return true;
  if (N == "subrange" || N == "ref_view" ||
      (N.ends_with("_view") && N != "owning_view" && N != "iota_view" &&
       N != "empty_view" && N != "single_view" && N != "repeat_view"))
    return true;
  return !N.empty() && (N == "reference_wrapper" || N == "initializer_list" ||
                        N == "move_only_function" || N == "function_ref" ||
                        N.contains("reference") || isLibraryIteratorType(T));
}

// A class with no data (a comparator, an allocator, a tag, a ranges
// algorithm object) holds nothing, so it holds no borrow.
static bool holdsNoData(const CXXRecordDecl *RD) {
  return RD->hasDefinition() && RD->isEmpty();
}

bool hasSafeCXXStdBorrowDecision(QualType T) {
  T = T.getCanonicalType().getNonReferenceType();
  const auto *RD = T->getAsCXXRecordDecl();
  StringRef N = getSafeCXXStdRecordName(RD);
  return N.empty() || isKnownStdBorrower(T, N) || holdsNoData(RD) ||
         getSafeCXXOwnsNote(RD).has_value();
}

static bool
containsSafeCXXBorrow(QualType T, unsigned Depth,
                      llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen);

// For a field: a std::pmr container borrows its resource, which for a field
// is the default one, so only its elements count (a std::pmr container of
// std::pmr containers, element by element). Seen is shared, so a type that
// holds itself through a container is looked at once.
static bool pmrElementsBorrow(QualType T, unsigned Depth,
                              llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen,
                              bool InPmr = false) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T.getCanonicalType()->getAsCXXRecordDecl());
  auto IsAlloc = [](const TemplateArgument &A) {
    return A.getKind() == TemplateArgument::Type &&
           isSafeCXXAllocatorView(A.getAsType());
  };
  // A pair or tuple element of a std::pmr container is built with the
  // container's allocator too (uses-allocator construction, piecewise).
  bool PairOrTuple = InPmr && CTSD && isInStd(CTSD) && CTSD->getIdentifier() &&
                     (CTSD->getName() == "pair" || CTSD->getName() == "tuple");
  if (PairOrTuple) {
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Type &&
          pmrElementsBorrow(A.getAsType(), Depth + 1, Seen, true))
        return true;
      if (A.getKind() == TemplateArgument::Pack)
        for (const TemplateArgument &P : A.pack_elements())
          if (P.getKind() == TemplateArgument::Type &&
              pmrElementsBorrow(P.getAsType(), Depth + 1, Seen, true))
            return true;
    }
    return false;
  }
  if (Depth > 64 || !CTSD || !isInStd(CTSD) ||
      !llvm::any_of(CTSD->getTemplateArgs().asArray(), IsAlloc))
    return containsSafeCXXBorrow(T, Depth, Seen);
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
    if (A.getKind() == TemplateArgument::Type && !IsAlloc(A) &&
        pmrElementsBorrow(A.getAsType(), Depth + 1, Seen, true))
      return true;
  return false;
}

static bool
containsSafeCXXBorrow(QualType T, unsigned Depth,
                      llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen) {
  // Seen visits each class once, so this only bounds the recursion. A limit
  // as low as a real nesting (a class template instance holding a vector of
  // shared_ptr to a class owning a set) refused classes that hold no borrow.
  if (Depth > 64)
    return true;
  T = T.getCanonicalType();
  if (T->isReferenceType() || T->isMemberPointerType())
    return true;
  if (T->isPointerType())
    return !T->isFunctionPointerType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return containsSafeCXXBorrow(AT->getElementType(), Depth + 1, Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // A type that contains itself through a template argument (CRTP) is
  // looked at once.
  if (!Seen.insert(RD->getCanonicalDecl()).second)
    return false;
  StringRef N = stdRecordName(T);
  // Range views (take_view, ref_view, subrange, ...) refer to their range.
  if (isKnownStdBorrower(T, N))
    return true;
  // Fails closed: a std class holds a borrow unless its note says it owns
  // its data (std::error_code points at its category; its name says
  // nothing).
  if (!N.empty() && getSafeCXXOwnsNote(RD) != true)
    return !holdsNoData(RD);
  // A node handle owns its node, whose element is the container's: its
  // template arguments are the library's node types, which hold raw
  // pointers to their neighbours.
  if (N.contains("node_handle")) {
    for (StringRef Member : {"value_type", "key_type", "mapped_type"})
      for (const NamedDecl *ND :
           RD->lookup(&RD->getASTContext().Idents.get(Member)))
        if (const auto *TD = dyn_cast<TypedefNameDecl>(ND);
            TD && containsSafeCXXBorrow(TD->getUnderlyingType(), Depth + 1,
                                        Seen))
          return true;
    return false;
  }
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Type &&
          containsSafeCXXBorrow(A.getAsType(), Depth + 1, Seen))
        return true;
      if (A.getKind() == TemplateArgument::Pack)
        for (const TemplateArgument &P : A.pack_elements())
          if (P.getKind() == TemplateArgument::Type &&
              containsSafeCXXBorrow(P.getAsType(), Depth + 1, Seen))
            return true;
    }
  // An owner holds what Owner(T) names, and what its bases hold.
  if (isSafeCXXOwnerClass(RD) && RD->hasDefinition()) {
    if (const auto *OA = RD->getAttr<OwnerAttr>();
        OA && OA->getDerefTypeLoc() &&
        containsSafeCXXBorrow(OA->getDerefType(), Depth + 1, Seen))
      return true;
    for (const CXXBaseSpecifier &B : RD->bases())
      if (!isSafeCXXOwnerPrivateBase(RD, B) &&
          containsSafeCXXBorrow(B.getType(), Depth + 1, Seen))
        return true;
  }
  // A plain library class (TrustedInterface) holds no borrows through
  // its fields: they are the library's business, as for an owner.
  if (N.empty() && !isSafeCXXOwnerClass(RD) && !isSafeCXXLibraryClass(RD) &&
      RD->hasDefinition()) {
    for (const FieldDecl *F : RD->fields())
      // A std::pmr field not marked [[clang::lifetime]] is on the default
      // resource (Sema checks what builds it): only its elements may borrow.
      if (F->hasAttr<LifetimeFieldAttr>()
              ? containsSafeCXXBorrow(F->getType(), Depth + 1, Seen)
              : pmrElementsBorrow(F->getType(), Depth + 1, Seen))
        return true;
    for (const CXXBaseSpecifier &B : RD->bases())
      if (containsSafeCXXBorrow(B.getType(), Depth + 1, Seen))
        return true;
  }
  return false;
}
bool containsSafeCXXBorrow(QualType T) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 8> Seen;
  return containsSafeCXXBorrow(T, 0, Seen);
}

// The order of the checks is the precedence the call checks rely on: a span
// of views is a container of views before it is a view.
SafeCXXBorrowShape getSafeCXXBorrowShape(QualType T) {
  if (T.isNull() || T->isDependentType())
    return SafeCXXBorrowShape::Unknown;
  if (T->isReferenceType())
    return SafeCXXBorrowShape::Reference;
  T = T.getCanonicalType();
  if (const auto *RD = T->getAsCXXRecordDecl(); RD && RD->isLambda())
    return SafeCXXBorrowShape::Closure;
  if (!getSafeCXXContainedView(T).isNull())
    return SafeCXXBorrowShape::ViewContainer;
  if (isLibraryIteratorType(T))
    return SafeCXXBorrowShape::Iterator;
  if (isGslPointerType(T))
    return SafeCXXBorrowShape::View;
  if (T->isPointerType() || T->isNullPtrType())
    return SafeCXXBorrowShape::Pointer;
  return containsSafeCXXBorrow(T) ? SafeCXXBorrowShape::Unknown
                                  : SafeCXXBorrowShape::None;
}

static bool
isReadOnlyView(QualType T, unsigned Depth,
               llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Visiting);

// A view's element type E (span<E>, an iterator's E&, a const T*): reads
// only if E is const and, when E itself holds a borrow (span<const
// span<Node>>), that borrow only reads too: a const view still writes what
// it views.
static bool
readsOnlyThrough(QualType E, unsigned Depth,
                 llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Visiting) {
  if (!E.isConstQualified())
    return false;
  return !containsSafeCXXBorrow(E) ||
         isReadOnlyView(E.getUnqualifiedType(), Depth + 1, Visiting);
}

static bool
isReadOnlyView(QualType T, unsigned Depth,
               llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Visiting) {
  if (Depth > 8)
    return false;
  // std::pmr's allocator: a container on an arena hands out nothing of the
  // arena; several containers may share one, as they share the heap.
  if (isSafeCXXAllocatorView(T))
    return true;
  // Its fields are plain values and read-only views, or it isn't one.
  if (hasLibraryLifetimeFields(T.getCanonicalType()->getAsCXXRecordDecl()))
    return true;
  if (T->isReferenceType() || T->isPointerType())
    return readsOnlyThrough(T->getPointeeType(), Depth, Visiting);
  T = T.getCanonicalType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return isReadOnlyView(AT->getElementType(), Depth + 1, Visiting);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  if (isInStd(RD)) {
    StringRef N = stdRecordName(T);
    // Nobody writes what an immutable view (error_code) points at.
    if (N == "basic_string_view" || isSafeCXXImmutableView(T))
      return true;
    const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
    QualType Arg0 =
        CTSD && CTSD->getTemplateArgs().size() > 0 &&
                CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type
            ? CTSD->getTemplateArgs()[0].getAsType()
            : QualType();
    if (N == "span")
      return !Arg0.isNull() && readsOnlyThrough(Arg0, Depth, Visiting);
    // An initializer_list's elements are always const.
    if (N == "initializer_list")
      return !Arg0.isNull() &&
             readsOnlyThrough(Arg0.withConst(), Depth, Visiting);
    if (isLibraryIteratorType(T)) {
      for (const NamedDecl *ND :
           RD->lookup(&RD->getASTContext().Idents.get("reference")))
        if (const auto *TD = dyn_cast<TypedefNameDecl>(ND))
          return isReadOnlyView(TD->getUnderlyingType(), Depth + 1, Visiting);
      return false;
    }
    // An optional, array or vector of views reads only if its element does.
    if (QualType In = getSafeCXXContainedView(T); !In.isNull())
      return isReadOnlyView(In, Depth + 1, Visiting);
    return false;
  }
  if (isSafeCXXTrustedClass(RD) || !RD->hasDefinition())
    return false;
  const CXXRecordDecl *Def = RD->getDefinition();
  // A class met again inside itself (a list node's const Node *next) is
  // judged by the visit already under way.
  if (!Visiting.insert(Def->getCanonicalDecl()).second)
    return true;
  auto ReadsOnly = [&](QualType M) {
    // An __unsafe class held by value may write through anything it holds,
    // whatever its fields show.
    if (const auto *MRD = M->getBaseElementTypeUnsafe()->getAsCXXRecordDecl();
        MRD && isSafeCXXTrustedClass(MRD))
      return false;
    return !containsSafeCXXBorrow(M) || isReadOnlyView(M, Depth + 1, Visiting);
  };
  bool Reads = llvm::all_of(Def->bases(),
                            [&](const CXXBaseSpecifier &B) {
                              return ReadsOnly(B.getType());
                            }) &&
               llvm::all_of(Def->fields(), [&](const FieldDecl *F) {
                 return ReadsOnly(F->getType());
               });
  Visiting.erase(Def->getCanonicalDecl());
  return Reads;
}

bool isSafeCXXReadOnlyView(QualType T) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 8> Visiting;
  return isReadOnlyView(T.getNonReferenceType(), 0, Visiting);
}
} // namespace clang::lifetimes

namespace clang::lifetimes {
static const ParmVarDecl *mainParam(const Expr *E, unsigned Index) {
  const auto *DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts());
  const auto *P = DRE ? dyn_cast<ParmVarDecl>(DRE->getDecl()) : nullptr;
  const auto *FD = P ? dyn_cast<FunctionDecl>(P->getDeclContext()) : nullptr;
  if (!FD || !FD->isMain() || FD->getNumParams() < 2 ||
      !FD->getParamDecl(0)->getType()->isIntegerType() ||
      P->getFunctionScopeIndex() != Index)
    return nullptr;
  return P;
}
bool isMainArgvExpr(const Expr *E) { return mainParam(E, 1); }
bool isMainArgcExpr(const Expr *E) { return mainParam(E, 0); }
bool isMainArgvRange(const Expr *First, const Expr *Last) {
  const auto *Add = dyn_cast<BinaryOperator>(Last->IgnoreParenImpCasts());
  if (!isMainArgvExpr(First) || !Add || Add->getOpcode() != BO_Add)
    return false;
  return (isMainArgvExpr(Add->getLHS()) && isMainArgcExpr(Add->getRHS())) ||
         (isMainArgcExpr(Add->getLHS()) && isMainArgvExpr(Add->getRHS()));
}
} // namespace clang::lifetimes
