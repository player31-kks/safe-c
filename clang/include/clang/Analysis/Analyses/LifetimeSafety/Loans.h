//===- Loans.h - Loan and Access Path Definitions --------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the Loan and AccessPath structures, which represent
// borrows of storage locations, and the LoanManager, which manages the
// creation and retrieval of loans during lifetime analysis.
//
//===----------------------------------------------------------------------===//
#ifndef LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_LOANS_H
#define LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_LOANS_H

#include "clang/AST/Decl.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/ExprCXX.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Utils.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/Allocator.h"
#include "llvm/Support/raw_ostream.h"

namespace clang::lifetimes::internal {

using LoanID = utils::ID<struct LoanTag>;
inline llvm::raw_ostream &operator<<(llvm::raw_ostream &OS, LoanID ID) {
  return OS << ID.Value;
}

/// Represents one step in an access path: either a field access or an
/// access to an unnamed interior region (denoted by '*').
///
/// Examples:
///   - Field access: `obj.field` has PathElement 'field'
///   - Interior access: `owner.*` has '*'
///    - In `std::string s; std::string_view v = s;`, v has loan to s.*
///    - Array element: `arr[i]` has PathElement '*' (same as interior access)
class PathElement {
public:
  // Safe C++ splits the interior step in two. Interior ('*') is exactly one
  // step to an element of a library container or view (v[0], *it, a
  // string_view of a string), so two equal '*' paths name the same element.
  // AnyDepth ('**') is where a function's result may point when it borrows
  // from an argument: the object itself, a field, or anything below, so
  // equal '**' paths may still name different places (Lean:
  // SafeCxx/Sound.lean, stated_unsound).
  //
  // A range-for over a container that owns its elements refines '*' for the
  // loop variable (see FactsGenerator's note above trackLoopElements):
  // LoopElement ('[L]') is the element loop L visits in its current pass,
  // EarlierLoopElement ('[L']') any element it visited in an earlier pass of
  // the same run. Both are '*' steps to every other test; [L] and [L'] of
  // one loop are the one pair of interior steps known to be apart.
  enum class Kind {
    Field,
    Interior,
    AnyDepth,
    LoopElement,
    EarlierLoopElement
  };

  static PathElement getField(const FieldDecl &FD) {
    return PathElement(Kind::Field, &FD);
  }
  static PathElement getInterior() {
    return PathElement(Kind::Interior, nullptr);
  }
  static PathElement getAnyDepth() {
    return PathElement(Kind::AnyDepth, nullptr);
  }
  static PathElement getLoopElement(const Stmt &Loop, bool Earlier) {
    return PathElement(Earlier ? Kind::EarlierLoopElement : Kind::LoopElement,
                       &Loop);
  }

  bool isField() const { return K == Kind::Field; }
  bool isInterior() const { return K != Kind::Field; }
  bool isAnyDepth() const { return K == Kind::AnyDepth; }
  bool isLoopElement() const {
    return K == Kind::LoopElement || K == Kind::EarlierLoopElement;
  }
  bool isEarlierLoopElement() const { return K == Kind::EarlierLoopElement; }
  const FieldDecl *getFieldDecl() const {
    return isField() ? static_cast<const FieldDecl *>(Ptr) : nullptr;
  }
  const Stmt *getLoop() const {
    return isLoopElement() ? static_cast<const Stmt *>(Ptr) : nullptr;
  }
  /// Whether two equal steps are known to reach the same place: not '**'
  /// and not [L'], which both stand for several places.
  bool namesOnePlace() const {
    return K != Kind::AnyDepth && K != Kind::EarlierLoopElement;
  }
  /// The pair of steps known to reach different places although both are
  /// interior: this pass's element of a loop and an earlier pass's.
  bool isApartFrom(const PathElement &Other) const {
    return isLoopElement() && Other.isLoopElement() &&
           getLoop() == Other.getLoop() &&
           isEarlierLoopElement() != Other.isEarlierLoopElement();
  }
  /// Whether the steps may reach the same place, for tests where a match
  /// is the cautious answer (an expiry, a move, a change of the object):
  /// a loop step may be any element ('*'), except its other-pass sibling.
  bool mayMatch(const PathElement &Other) const {
    if (isLoopElement() || Other.isLoopElement()) {
      auto ElementLike = [](const PathElement &E) {
        return E.isLoopElement() || E.K == Kind::Interior;
      };
      return ElementLike(*this) && ElementLike(Other) && !isApartFrom(Other);
    }
    return *this == Other;
  }

  bool operator==(const PathElement &Other) const {
    return K == Other.K && Ptr == Other.Ptr;
  }
  bool operator!=(const PathElement &Other) const { return !(*this == Other); }

  void dump(llvm::raw_ostream &OS) const {
    if (isField())
      OS << "." << getFieldDecl()->getNameAsString();
    else if (isAnyDepth())
      OS << ".**";
    else if (isLoopElement())
      OS << ".[" << getLoop() << (isEarlierLoopElement() ? "']" : "]");
    else
      OS << ".*";
  }

private:
  PathElement(Kind K, const void *Ptr) : K(K), Ptr(Ptr) {}
  Kind K;
  // The field of a Field step, the range-for statement of a loop step.
  const void *Ptr;
};

/// Represents the base of a placeholder access path, which is a function
/// parameter, the implicit 'this' object of an instance method, or a field of
/// the enclosing class. Placeholder paths never expire within the function
/// scope, as they represent storage from the caller's or object's scope.
class PlaceholderBase : public llvm::FoldingSetNode {
  llvm::PointerUnion<const ParmVarDecl *, const CXXMethodDecl *,
                     const FieldDecl *>
      ParamMethodOrField;

public:
  PlaceholderBase(const ParmVarDecl *PVD) : ParamMethodOrField(PVD) {}
  PlaceholderBase(const CXXMethodDecl *MD) : ParamMethodOrField(MD) {}
  PlaceholderBase(const FieldDecl *FD) : ParamMethodOrField(FD) {}

  const ParmVarDecl *getParmVarDecl() const {
    return dyn_cast<const ParmVarDecl *>(ParamMethodOrField);
  }

  const CXXMethodDecl *getImplicitThisParent() const {
    return dyn_cast<const CXXMethodDecl *>(ParamMethodOrField);
  }

  const FieldDecl *getFieldDecl() const {
    return dyn_cast<const FieldDecl *>(ParamMethodOrField);
  }

  using KeyTy = llvm::PointerUnion<const ParmVarDecl *, const CXXMethodDecl *,
                                   const FieldDecl *>;

  static void Profile(llvm::FoldingSetNodeID &ID, KeyTy ParamMethodOrField) {
    ID.AddPointer(ParamMethodOrField.getOpaqueValue());
  }

  void Profile(llvm::FoldingSetNodeID &ID) const {
    Profile(ID, ParamMethodOrField);
  }
};

/// Represents the storage location being borrowed, e.g., a specific stack
/// variable or a field within it: var.field.*
///
/// An AccessPath consists of:
///   - A base: either a ValueDecl, MaterializeTemporaryExpr, or PlaceholderBase
///   - A sequence of PathElements representing field accesses or interior
///   regions
///
/// Examples:
///   - `x` -> Base=x, Elements=[]
///   - `x.field` -> Base=x, Elements=[.field]
///   - `x.*` (e.g., string_view from string) -> Base=x, Elements=[.*]
///   - `x.field.*` -> Base=x, Elements=[.field, .*]
///   - `$param.field` -> Base=$param, Elements=[.field]
///
/// TODO: Model access paths of other types, e.g. heap and globals.
class AccessPath {
  /// The base of the access path: a variable, temporary, placeholder, or an
  /// allocation expression (a `CXXNewExpr` or an allocating `CallExpr`).
  ///
  /// NOTE: Keep the number of alternatives low; PointerUnion packs the
  /// discriminator in the low bits of the pointer, so more alternatives
  /// require more alignment than 32-bit builds can always provide.
  const llvm::PointerUnion<const clang::ValueDecl *, const PlaceholderBase *,
                           const clang::Expr *>
      Base;
  /// The path elements representing field accesses and access to unnamed
  /// interior regions.
  llvm::SmallVector<PathElement, 1> Elements;

public:
  AccessPath(const clang::ValueDecl *D) : Base(D) {}
  AccessPath(const clang::MaterializeTemporaryExpr *MTE) : Base(MTE) {}
  AccessPath(const PlaceholderBase *PB) : Base(PB) {}
  AccessPath(const clang::CXXNewExpr *New) : Base(New) {}
  AccessPath(const clang::CallExpr *CE) : Base(CE) {}

  /// Creates an extended access path by appending a path element.
  /// Example: AccessPath(x_path, field) creates path to `x.field`.
  AccessPath(const AccessPath &Other, PathElement E)
      : Base(Other.Base), Elements(Other.Elements) {
    Elements.push_back(E);
  }
  /// The path with Other's base and the steps Elems.
  AccessPath(const AccessPath &Other, llvm::ArrayRef<PathElement> Elems)
      : Base(Other.Base), Elements(Elems.begin(), Elems.end()) {}

  const clang::ValueDecl *getAsValueDecl() const {
    return dyn_cast<const clang::ValueDecl *>(Base);
  }

  const clang::MaterializeTemporaryExpr *getAsMaterializeTemporaryExpr() const {
    return dyn_cast_or_null<clang::MaterializeTemporaryExpr>(
        dyn_cast<const clang::Expr *>(Base));
  }

  const PlaceholderBase *getAsPlaceholderBase() const {
    return dyn_cast<const PlaceholderBase *>(Base);
  }

  /// Returns the allocation expression that created this loan: a
  /// `CXXNewExpr` or an allocating `CallExpr`.
  const clang::Expr *getAsAllocation() const {
    const auto *E = dyn_cast<const clang::Expr *>(Base);
    return isa_and_nonnull<clang::CXXNewExpr, clang::CallExpr>(E) ? E : nullptr;
  }

  bool operator==(const AccessPath &RHS) const {
    return Base == RHS.Base && Elements == RHS.Elements;
  }
  bool operator!=(const AccessPath &RHS) const { return !(*this == RHS); }

  /// Returns true if this path is a prefix of Other (or same as Other).
  /// Examples:
  ///   - `x` is a prefix of `x`, `x.field`, `x.field.*`
  ///   - `x.field` is a prefix of `x.field` and `x.field.nested`
  ///   - `x.field` is NOT a prefix of `x.other_field`
  /// Every caller asks whether a change to (or the end of) this place may
  /// reach Other, so a loop step matches any element but its other-pass
  /// sibling (PathElement::mayMatch).
  bool isPrefixOf(const AccessPath &Other) const {
    if (Base != Other.Base || Elements.size() > Other.Elements.size())
      return false;
    return std::equal(Elements.begin(), Elements.end(), Other.Elements.begin(),
                      [](const PathElement &A, const PathElement &B) {
                        return A.mayMatch(B);
                      });
  }

  /// Returns true if this path is a strict prefix of Other.
  /// Example:
  ///   - `x` is a strict prefix of `x.field` but NOT of `x`
  bool isStrictPrefixOf(const AccessPath &Other) const {
    return Elements.size() < Other.Elements.size() && isPrefixOf(Other);
  }
  llvm::ArrayRef<PathElement> getElements() const { return Elements; }

  void dump(llvm::raw_ostream &OS) const;
};

/// Represents a component of an access path: either a named field access or an
/// abstract unnamed interior region (denoted by '*').
///
/// The interior access (`*`) represents the borrowable content of an object
/// without exposing its internal implementation details. It may abstract over
/// multiple underlying fields or memory regions.
///
/// Examples:
///   - `int* p = &x;` creates a loan to `x`
///   - `std::string_view v = s;` creates a loan to `s.*` (interior)
///   - `int* p = &obj.field;` creates a loan to `obj.field`
///   - Parameter loans have no IssueExpr (created at function entry)
class Loan {
  const LoanID ID;
  const AccessPath Path;
  /// The expression that creates the loan, e.g., &x. Optional for placeholder
  /// loans.
  const Expr *IssueExpr;

public:
  Loan(LoanID ID, AccessPath Path, const Expr *IssueExpr = nullptr)
      : ID(ID), Path(Path), IssueExpr(IssueExpr) {}

  LoanID getID() const { return ID; }
  const AccessPath &getAccessPath() const { return Path; }
  const Expr *getIssueExpr() const { return IssueExpr; }

  void dump(llvm::raw_ostream &OS) const;
};

/// Manages the creation, storage and retrieval of loans.
class LoanManager {

public:
  explicit LoanManager(llvm::BumpPtrAllocator &Alloc) : LoanAllocator(Alloc) {}

  Loan *createLoan(AccessPath Path, const Expr *IssueExpr = nullptr) {
    void *Mem = LoanAllocator.Allocate<Loan>();
    auto *NewLoan = new (Mem) Loan(getNextLoanID(), Path, IssueExpr);
    AllLoans.push_back(NewLoan);
    return NewLoan;
  }

  Loan *createPlaceholderLoan(const ParmVarDecl *PVD) {
    return createLoan(AccessPath(getOrCreatePlaceholderBase(PVD)));
  }
  Loan *createPlaceholderLoan(const CXXMethodDecl *MD) {
    return createLoan(AccessPath(getOrCreatePlaceholderBase(MD)));
  }
  Loan *createPlaceholderLoan(const FieldDecl *FD) {
    return createLoan(AccessPath(getOrCreatePlaceholderBase(FD)));
  }

  /// Safe C++: the P.** loan a reference parameter P gets on what it refers
  /// to points into (see FactsGenerator::issuePlaceholderLoans). Loans derived
  /// from P's own loan (P.f, P.*) are not marked.
  void markParamTargetsLoan(LoanID ID) { ParamTargetsLoans.insert(ID.Value); }
  /// Safe C++: the $this.** loan a view class's method gives the view
  /// object, standing for what the view refers to, and loans derived from it.
  void markThisTargetsLoan(LoanID ID) { ThisTargetsLoans.insert(ID.Value); }
  bool isThisTargetsLoan(LoanID ID) const {
    return ThisTargetsLoans.contains(ID.Value);
  }
  bool isParamTargetsLoan(LoanID ID) const {
    return ParamTargetsLoans.contains(ID.Value);
  }
  const llvm::DenseSet<unsigned> &getParamTargetsLoans() const {
    return ParamTargetsLoans;
  }

  const Loan *getLoan(LoanID ID) const {
    assert(ID.Value < AllLoans.size());
    return AllLoans[ID.Value];
  }

  llvm::ArrayRef<const Loan *> getLoans() const { return AllLoans; }

  /// Safe C++: the loan of a part of \p LID's object: a field (`s.f` for
  /// `s`) or the region inside it (`v.*` for `v`), made once per pair.
  /// Paths are capped (MaxInteriorDepth interior steps, MaxPathLength steps in
  /// all) so a loop that keeps borrowing from its own result terminates; at
  /// the cap a loan is its own part, and isSaturated tells the checker it may
  /// stand for anything below it.
  static constexpr unsigned MaxInteriorDepth = 4;
  static constexpr unsigned MaxPathLength = 8;
  LoanID getExtendedLoan(LoanID LID, PathElement E) {
    const void *Key = E.isField() ? static_cast<const void *>(E.getFieldDecl())
                      : E.isAnyDepth()
                          ? static_cast<const void *>(&AnyDepthKey)
                          : static_cast<const void *>(&InteriorKey);
    auto [It, New] = ExtendedLoans.try_emplace({LID.Value, Key}, LID.Value);
    if (!New)
      return LoanID{It->second};
    const Loan *L = getLoan(LID);
    const AccessPath &P = L->getAccessPath();
    if (isSaturated(P) ||
        (E.isInterior() && interiorDepth(P) + 1 >= MaxInteriorDepth))
      return LID;
    LoanID Result = createLoan(AccessPath(P, E), L->getIssueExpr())->getID();
    ExtendedLoans[{LID.Value, Key}] = Result.Value;
    if (isThisTargetsLoan(LID))
      markThisTargetsLoan(Result);
    return Result;
  }
  LoanID getInteriorLoan(LoanID LID) {
    return getExtendedLoan(LID, PathElement::getInterior());
  }
  /// Safe C++ range-for (FactsGenerator::trackLoopElements). The loan of the
  /// element \p Loop visits in this pass, from the loop variable's loan of
  /// what it iterates; \p LID itself when that path is saturated.
  LoanID getLoopElementLoan(LoanID LID, const Stmt &Loop) {
    return rewriteLoopSteps(LID, Loop, LoopOp::Element);
  }
  /// \p LID with Loop's steps aged: at the start of a pass [L] becomes [L'];
  /// when the loop starts over (\p Restart) both become '*'.
  LoanID ageLoopSteps(LoanID LID, const Stmt &Loop, bool Restart) {
    return rewriteLoopSteps(LID, Loop,
                            Restart ? LoopOp::Restart : LoopOp::Pass);
  }
  static unsigned interiorDepth(const AccessPath &P) {
    return llvm::count_if(P.getElements(),
                          [](const PathElement &E) { return E.isInterior(); });
  }
  static bool isSaturated(const AccessPath &P) {
    return P.getElements().size() + 1 >= MaxPathLength ||
           interiorDepth(P) + 1 >= MaxInteriorDepth;
  }

private:
  static inline char InteriorKey;
  static inline char AnyDepthKey;
  llvm::DenseMap<std::pair<uint32_t, const void *>, uint32_t> ExtendedLoans;
  // Made once per (loan, loop, op), so the loan set stays finite.
  enum class LoopOp { Element, Pass, Restart };
  LoanID rewriteLoopSteps(LoanID LID, const Stmt &Loop, LoopOp Op);
  llvm::DenseMap<std::pair<uint32_t, std::pair<const void *, unsigned>>,
                 uint32_t>
      LoopLoans;
  LoanID getNextLoanID() { return NextLoanID++; }

  /// Gets or creates a placeholder base for a given parameter, method, or
  /// field.
  const PlaceholderBase *getOrCreatePlaceholderBase(const ParmVarDecl *PVD);
  const PlaceholderBase *getOrCreatePlaceholderBase(const CXXMethodDecl *MD);
  const PlaceholderBase *getOrCreatePlaceholderBase(const FieldDecl *FD);

  LoanID NextLoanID{0};

  llvm::FoldingSet<PlaceholderBase> PlaceholderBases;

  /// TODO(opt): Profile and evaluate the usefullness of small buffer
  /// optimisation.
  llvm::SmallVector<const Loan *> AllLoans;
  llvm::DenseSet<unsigned> ParamTargetsLoans;
  llvm::DenseSet<unsigned> ThisTargetsLoans;
  llvm::BumpPtrAllocator &LoanAllocator;
};
} // namespace clang::lifetimes::internal

#endif // LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_LOANS_H
