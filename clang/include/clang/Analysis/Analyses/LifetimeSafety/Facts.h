//===- Facts.h - Lifetime Analysis Facts and Fact Manager ------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines Facts, which are atomic lifetime-relevant events (such as
// loan issuance, loan expiration, origin flow, and use), and the FactManager,
// which manages the storage and retrieval of facts for each CFG block.
//
//===----------------------------------------------------------------------===//
#ifndef LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTS_H
#define LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTS_H

#include "clang/AST/Decl.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Loans.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Origins.h"
#include "clang/Analysis/Analyses/LifetimeSafety/Utils.h"
#include "clang/Analysis/AnalysisDeclContext.h"
#include "clang/Analysis/CFG.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/PointerUnion.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/Allocator.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/raw_ostream.h"
#include <cstdint>
#include <optional>
#include <type_traits>

namespace clang::lifetimes {

/// How an origin is used: by an expression, or implicitly at scope exit by a
/// destructor or a cleanup callback that may read the borrows it holds.
enum class UseKind { Explicit, Destructor, Cleanup };

/// Where and how an origin is used, for diagnostics.
class UseSite {
  /// The use expression for an explicit use, or the variable destroyed or
  /// cleaned up for an implicit one. Null for an explicit use known only by
  /// its location.
  llvm::PointerUnion<const Expr *, const VarDecl *> ExprOrVD;
  /// Used when there is no expression.
  SourceLocation Loc;
  UseKind Kind = UseKind::Explicit;

  UseSite(llvm::PointerUnion<const Expr *, const VarDecl *> ExprOrVD,
          SourceLocation Loc, UseKind Kind)
      : ExprOrVD(ExprOrVD), Loc(Loc), Kind(Kind) {}

public:
  static UseSite fromExpr(const Expr &E) {
    return UseSite(&E, SourceLocation(), UseKind::Explicit);
  }
  static UseSite at(SourceLocation Loc) {
    return UseSite(nullptr, Loc, UseKind::Explicit);
  }
  static UseSite scopeExit(SourceLocation Loc, const VarDecl &VD,
                           UseKind Kind) {
    assert((Kind == UseKind::Destructor || Kind == UseKind::Cleanup) &&
           "scope-exit uses are destructor or cleanup uses");
    return UseSite(&VD, Loc, Kind);
  }

  UseKind getKind() const { return Kind; }
  /// Null for an implicit use or one known only by its location.
  const Expr *getExpr() const {
    return dyn_cast_if_present<const Expr *>(ExprOrVD);
  }
  /// The variable destroyed or cleaned up, for implicit uses.
  const VarDecl *getScopeExitVD() const {
    return dyn_cast_if_present<const VarDecl *>(ExprOrVD);
  }
  SourceLocation getLoc() const {
    if (const Expr *E = getExpr())
      return E->getExprLoc();
    return Loc;
  }
  /// Empty unless there is a use expression.
  SourceRange getRange() const {
    if (const Expr *E = getExpr())
      return E->getSourceRange();
    return SourceRange();
  }
};

} // namespace clang::lifetimes

namespace clang::lifetimes::internal {

class FactsGenerator;
class LoanPropagationAnalysis;

using FactID = utils::ID<struct FactTag>;

/// An abstract base class for a single, atomic lifetime-relevant event.
class Fact {

public:
  enum class Kind : uint8_t {
    /// A new loan is issued from a borrow expression (e.g., &x).
    Issue,
    /// A loan expires as its underlying storage is freed (e.g., variable goes
    /// out of scope).
    Expire,
    /// An origin is propagated from a source to a destination (e.g., p = q).
    /// This can also optionally kill the destination origin before flowing into
    /// it. Otherwise, the source's loan set is merged into the destination's
    /// loan set.
    OriginFlow,
    /// An origin is used (eg. appears as l-value expression like DeclRefExpr).
    Use,
    /// An origin that is moved (e.g., passed to an rvalue reference parameter).
    MovedOrigin,
    /// A marker for a specific point in the code, for testing.
    TestPoint,
    /// An origin that escapes the function scope (e.g., via return).
    OriginEscapes,
    /// An origin is invalidated (e.g. vector resized, `delete` called).
    InvalidateOrigin,
    /// All loans of an origin are cleared.
    KillOrigin,
    /// Safe C++: a call whose arguments are checked against each other.
    SafeCXXCall,
    /// Safe C++: a range-for starts over or starts a pass (LoopPassFact).
    LoopPass,
  };

private:
  Kind K;
  FactID ID;

protected:
  Fact(Kind K) : K(K) {}

public:
  virtual ~Fact() = default;
  Kind getKind() const { return K; }

  void setID(FactID ID) { this->ID = ID; }
  FactID getID() const { return ID; }

  template <typename T> const T *getAs() const {
    if (T::classof(this))
      return static_cast<const T *>(this);
    return nullptr;
  }

  virtual void dump(llvm::raw_ostream &OS, const LoanManager &,
                    const OriginManager &,
                    const LoanPropagationAnalysis *LPA = nullptr) const;
};

/// A `ProgramPoint` identifies a location in the CFG by pointing to a specific
/// `Fact`. identified by a lifetime-related event (`Fact`).
///
/// A `ProgramPoint` has "after" semantics: it represents the location
/// immediately after its corresponding `Fact`.
using ProgramPoint = const Fact *;

class IssueFact : public Fact {
  LoanID LID;
  OriginID OID;

public:
  static bool classof(const Fact *F) { return F->getKind() == Kind::Issue; }

  IssueFact(LoanID LID, OriginID OID) : Fact(Kind::Issue), LID(LID), OID(OID) {}
  LoanID getLoanID() const { return LID; }
  OriginID getOriginID() const { return OID; }
  void dump(llvm::raw_ostream &OS, const LoanManager &LM,
            const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// When an AccessPath expires (e.g., a variable goes out of scope), all loans
/// that are associated with this path expire. For example, if `x` expires, then
/// the loan to `x` expires.
class ExpireFact : public Fact {
  // The access path that expires.
  AccessPath AP;

  // Expired origin (e.g., its variable goes out of scope).
  std::optional<OriginID> OID;
  SourceLocation ExpiryLoc;
  // Safe C++: set at the entry of one of this try statement's handlers. The
  // fact then ends every loan not proven to be taken outside the try block,
  // whatever it points to, and AP is unused (see LifetimeChecker::checkExpiry).
  const CXXTryStmt *Try = nullptr;

public:
  static bool classof(const Fact *F) { return F->getKind() == Kind::Expire; }

  ExpireFact(AccessPath AP, SourceLocation ExpiryLoc,
             std::optional<OriginID> OID = std::nullopt)
      : Fact(Kind::Expire), AP(AP), OID(OID), ExpiryLoc(ExpiryLoc) {}
  ExpireFact(const CXXTryStmt *Try, SourceLocation HandlerLoc)
      : Fact(Kind::Expire), AP(static_cast<const ValueDecl *>(nullptr)),
        ExpiryLoc(HandlerLoc), Try(Try) {}

  const CXXTryStmt *getHandledTry() const { return Try; }
  const AccessPath &getAccessPath() const { return AP; }
  std::optional<OriginID> getOriginID() const { return OID; }
  SourceLocation getExpiryLoc() const { return ExpiryLoc; }

  void dump(llvm::raw_ostream &OS, const LoanManager &LM,
            const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

class OriginFlowFact : public Fact {
  OriginID OIDDest;
  OriginID OIDSrc;
  // True if the destination origin should be killed (i.e., its current loans
  // cleared) before the source origin's loans are flowed into it.
  bool KillDest;
  // Safe C++: the destination borrows the region inside each source loan's
  // object (`v[0]` borrows `v.*`), not the object itself.
  bool Interior;
  // Safe C++: the destination borrows this field of each source loan's object.
  const FieldDecl *Field;
  // Safe C++: the interior step is of unknown depth ('**'), not one element.
  bool AnyDepth;

public:
  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginFlow;
  }

  OriginFlowFact(OriginID OIDDest, OriginID OIDSrc, bool KillDest,
                 bool Interior = false, const FieldDecl *Field = nullptr,
                 bool AnyDepth = false)
      : Fact(Kind::OriginFlow), OIDDest(OIDDest), OIDSrc(OIDSrc),
        KillDest(KillDest), Interior(Interior), Field(Field),
        AnyDepth(AnyDepth) {}
  const FieldDecl *getField() const { return Field; }
  bool isAnyDepth() const { return AnyDepth; }

  OriginID getDestOriginID() const { return OIDDest; }
  OriginID getSrcOriginID() const { return OIDSrc; }
  bool getKillDest() const { return KillDest; }
  bool isInterior() const { return Interior; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents that an origin escapes the current scope through various means.
/// This is the base class for different escape scenarios.
class OriginEscapesFact : public Fact {
  OriginID OID;

public:
  /// The way an origin can escape the current scope.
  enum class EscapeKind : uint8_t {
    Return, /// Escapes via return statement.
    Field,  /// Escapes via assignment to a field.
    Global, /// Escapes via assignment to global storage.
    This,   /// Escapes via the enclosing object `this`, which outlives the
            /// method.
    Param,  /// Escapes via storage reachable through a reference parameter.
  } EscKind;

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes;
  }

  OriginEscapesFact(OriginID OID, EscapeKind EscKind)
      : Fact(Kind::OriginEscapes), OID(OID), EscKind(EscKind) {}
  OriginID getEscapedOriginID() const { return OID; }
  EscapeKind getEscapeKind() const { return EscKind; }
};

/// Represents that an origin escapes via a return statement.
class ReturnEscapeFact : public OriginEscapesFact {
  const Expr *ReturnExpr;

public:
  ReturnEscapeFact(OriginID OID, const Expr *ReturnExpr)
      : OriginEscapesFact(OID, EscapeKind::Return), ReturnExpr(ReturnExpr) {}

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes &&
           static_cast<const OriginEscapesFact *>(F)->getEscapeKind() ==
               EscapeKind::Return;
  }
  const Expr *getReturnExpr() const { return ReturnExpr; };
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents that an origin escapes via assignment to a field.
/// Example: `this->view = local_var;` where local_var outlives the assignment
/// but not the object containing the field.
class FieldEscapeFact : public OriginEscapesFact {
  const FieldDecl *FDecl;

public:
  FieldEscapeFact(OriginID OID, const FieldDecl *FDecl)
      : OriginEscapesFact(OID, EscapeKind::Field), FDecl(FDecl) {}

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes &&
           static_cast<const OriginEscapesFact *>(F)->getEscapeKind() ==
               EscapeKind::Field;
  }
  const FieldDecl *getFieldDecl() const { return FDecl; };
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents that an origin escapes via assignment to global or static
/// storage. Example: `global_storage = local_var;`
class GlobalEscapeFact : public OriginEscapesFact {
  const VarDecl *Global;

public:
  GlobalEscapeFact(OriginID OID, const VarDecl *VDecl)
      : OriginEscapesFact(OID, EscapeKind::Global), Global(VDecl) {}

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes &&
           static_cast<const OriginEscapesFact *>(F)->getEscapeKind() ==
               EscapeKind::Global;
  }
  const VarDecl *getGlobal() const { return Global; };
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents an origin escaping through the enclosing object `this`, which
/// outlives the current method. Emitted for `this` at function exit so a borrow
/// still held by the object there is seen as escaping -- e.g. a borrow captured
/// via [[clang::lifetime_capture_by_this]] that outlived the captured local is
/// reported as a use-after-scope.
class ThisEscapeFact : public OriginEscapesFact {
  SourceLocation Loc;

public:
  ThisEscapeFact(OriginID OID, SourceLocation Loc)
      : OriginEscapesFact(OID, EscapeKind::This), Loc(Loc) {}

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes &&
           static_cast<const OriginEscapesFact *>(F)->getEscapeKind() ==
               EscapeKind::This;
  }
  SourceLocation getLoc() const { return Loc; }
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents an origin escaping through storage reachable from a reference
/// parameter, which the caller can observe after the function returns.
/// Example: `out = local_view;` for a parameter `std::string_view &out`.
/// Emitted at function exit; only used to verify annotations, so it does not
/// keep the origin live.
class ParamEscapeFact : public OriginEscapesFact {
  const ParmVarDecl *Param;

public:
  ParamEscapeFact(OriginID OID, const ParmVarDecl *Param)
      : OriginEscapesFact(OID, EscapeKind::Param), Param(Param) {}

  static bool classof(const Fact *F) {
    return F->getKind() == Kind::OriginEscapes &&
           static_cast<const OriginEscapesFact *>(F)->getEscapeKind() ==
               EscapeKind::Param;
  }
  const ParmVarDecl *getParam() const { return Param; }
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

class UseFact : public Fact {
  UseSite Site;
  const OriginList *OList;

public:
  static bool classof(const Fact *F) { return F->getKind() == Kind::Use; }

  UseFact(const Expr &UseExpr, const OriginList *OList)
      : Fact(Kind::Use), Site(UseSite::fromExpr(UseExpr)), OList(OList) {}
  UseFact(const UseSite &ImplicitSite, const OriginList *OList)
      : Fact(Kind::Use), Site(ImplicitSite), OList(OList) {
    assert(Site.getKind() != UseKind::Explicit);
  }

  const OriginList *getUsedOrigins() const { return OList; }
  /// Null for an implicit use.
  const Expr *getUseExpr() const { return Site.getExpr(); }
  const UseSite &getUseSite() const { return Site; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Represents that an origin's storage has been invalidated by a container
/// operation (e.g., vector::push_back may reallocate, invalidating iterators).
/// Created when a container method that may invalidate references/iterators
/// is called on the container.
class InvalidateOriginFact : public Fact {
  OriginID OID;
  const Expr *InvalidationExpr;
  // Safe C++: a modifying call leaves the object itself in place, so only
  // borrows of its interior (`v.*`, `v.field.*`) are invalidated.
  bool InteriorOnly;
  // Safe C++: the call destroys and moves no element
  // (keepsSafeCXXElementReferences), so only iterators and other borrows that
  // are not plain element addresses are invalidated.
  bool KeepsElementReferences;
  // Safe C++: for a non-const call on a view class object, the origin of what
  // the object borrows. Those targets lie outside the object, so changing
  // the object leaves them in place even when their loan is written as a
  // path below the object's (P.** under P for a parameter's element).
  std::optional<OriginID> ObjectTargets;

public:
  static bool classof(const Fact *F) {
    return F->getKind() == Kind::InvalidateOrigin;
  }

  InvalidateOriginFact(OriginID OID, const Expr *InvalidationExpr,
                       bool InteriorOnly = false,
                       bool KeepsElementReferences = false,
                       std::optional<OriginID> ObjectTargets = std::nullopt)
      : Fact(Kind::InvalidateOrigin), OID(OID),
        InvalidationExpr(InvalidationExpr), InteriorOnly(InteriorOnly),
        KeepsElementReferences(KeepsElementReferences),
        ObjectTargets(ObjectTargets) {}

  bool isInteriorOnly() const { return InteriorOnly; }
  bool keepsElementReferences() const { return KeepsElementReferences; }
  std::optional<OriginID> getObjectTargets() const { return ObjectTargets; }
  OriginID getInvalidatedOrigin() const { return OID; }
  const Expr *getInvalidationExpr() const { return InvalidationExpr; }
  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Safe C++: the arguments of one call, for two checks the borrows at the
/// call answer. A mutable reference argument may not overlap any other
/// argument (Rust's rule for &mut). An iterator handed to a container method
/// must come from that container, and the two ends of an iterator range must
/// come from one container.
class SafeCXXCallFact : public Fact {
public:
  enum class ArgKind : uint8_t {
    Mutable,  // non-const reference or pointer, or the object of a modifying
              // method
    Shared,   // const reference, pointer to const, view, or a non-modifying
              // method's object
    Position, // an iterator that must come from the call's object
    RangeEnd, // the far end of an iterator range; see Partner
    Other,    // an iterator with no constraint (e.g. an output position)
  };
  /// A view-entry fact checks the views a call or an initializer puts into a
  /// container of several views that can write elements owning memory: each
  /// may overlap neither the views already in it nor the others it adds, so
  /// a function given the container may write through one element while it
  /// reads another.
  enum class ViewEntry : uint8_t {
    None,
    Target,   // the container, holding the views it had before
    Compare,  // added: must not overlap the target's views
    Pairwise, // added: must not overlap the target's or another Pairwise's
    Fill,     // may land in several elements (vector(n, v), fill, a
              // generator): refused
  };
  enum class LibraryAlias : uint8_t {
    None,
    Exchange,    // one of the two values std::swap or a member swap exchanges
    CopiedValue, // the value push_back/emplace_back/insert copies in
    Capture,     // a place a lambda given to an algorithm captures by
                 // non-const reference
    Inner,       // a borrow held inside another argument: compared only with
                 // the Capture places
  };
  struct Arg {
    OriginID OID;
    const Expr *E;
    ArgKind K;
    int Partner;  // for RangeEnd: index of the range's first iterator
    bool SameVar; // syntactically X.begin() / X.end() on the partner's X
    bool Writes;  // an iterator through which a library algorithm may write
    bool Output;  // an algorithm's output iterator (__result)
    // An in-place transform's output and the input it writes over: they
    // overlap on purpose.
    bool InPlace = false;
    // A user function's iterator: which of its ranges (its iterator
    // parameters grouped by container type), or -1. The callee assumes
    // iterators of different ranges do not alias, so they are compared.
    int Range = -1;
    // A user range iterator given to a constructor of a view class (or an
    // __unsafe class), which may keep it in a field. The constructor's body
    // assumes its iterators alias, but the class's methods see the fields as
    // apart: two writable ones must not overlap.
    bool Stored = false;
    // In a view-entry fact: how the argument enters the container.
    ViewEntry Entry = ViewEntry::None;
    // Library calls the standard defines for arguments that alias in one
    // way (see FactsGenerator::markLibraryAliases).
    LibraryAlias Alias = LibraryAlias::None;
  };

private:
  const Expr *Call;
  llvm::ArrayRef<Arg> Args;
  int Object; // index of the call's object in Args, or -1

public:
  static bool classof(const Fact *F) {
    return F->getKind() == Kind::SafeCXXCall;
  }
  SafeCXXCallFact(const Expr *Call, llvm::ArrayRef<Arg> Args, int Object)
      : Fact(Kind::SafeCXXCall), Call(Call), Args(Args), Object(Object) {}
  const Expr *getCall() const { return Call; }
  llvm::ArrayRef<Arg> getArgs() const { return Args; }
  int getObject() const { return Object; }
  bool isViewEntry() const {
    return !Args.empty() && llvm::any_of(Args, [](const Arg &A) {
      return A.Entry != ViewEntry::None;
    });
  }
};

/// Top-level origin of the expression which was found to be moved, e.g, when
/// being used as an argument to an r-value reference parameter.
class MovedOriginFact : public Fact {
  const OriginID MovedOrigin;
  const Expr *MoveExpr;

public:
  static bool classof(const Fact *F) {
    return F->getKind() == Kind::MovedOrigin;
  }

  MovedOriginFact(const Expr *MoveExpr, OriginID MovedOrigin)
      : Fact(Kind::MovedOrigin), MovedOrigin(MovedOrigin), MoveExpr(MoveExpr) {}

  OriginID getMovedOrigin() const { return MovedOrigin; }
  const Expr *getMoveExpr() const { return MoveExpr; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// A dummy-fact used to mark a specific point in the code for testing.
/// It is generated by recognizing a `void("__lifetime_test_point_...")` cast.
class TestPointFact : public Fact {
  StringRef Annotation;

public:
  static bool classof(const Fact *F) { return F->getKind() == Kind::TestPoint; }

  explicit TestPointFact(StringRef Annotation)
      : Fact(Kind::TestPoint), Annotation(Annotation) {}

  StringRef getAnnotation() const { return Annotation; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// All loans are cleared from an origin (e.g., assigning a callable without
/// tracked origins to std::function).
class KillOriginFact : public Fact {
  OriginID OID;

public:
  static bool classof(const Fact *F) {
    return F->getKind() == Kind::KillOrigin;
  }

  KillOriginFact(OriginID OID) : Fact(Kind::KillOrigin), OID(OID) {}

  OriginID getKilledOrigin() const { return OID; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

/// Safe C++ (FactsGenerator::trackLoopElements). When \p Loop starts over,
/// every loan's steps of Loop become '*'; at the start of each pass, [L]
/// becomes [L'], then the loop variable's element loans become [L].
class LoopPassFact : public Fact {
  const Stmt *Loop;
  std::optional<OriginID> LoopVar;

public:
  static bool classof(const Fact *F) { return F->getKind() == Kind::LoopPass; }

  /// \p LoopVar is empty when the loop starts over.
  LoopPassFact(const Stmt *Loop, std::optional<OriginID> LoopVar)
      : Fact(Kind::LoopPass), Loop(Loop), LoopVar(LoopVar) {}

  const Stmt *getLoop() const { return Loop; }
  bool isRestart() const { return !LoopVar; }
  OriginID getLoopVarOrigin() const { return *LoopVar; }

  void dump(llvm::raw_ostream &OS, const LoanManager &, const OriginManager &OM,
            const LoanPropagationAnalysis *LPA = nullptr) const override;
};

class FactManager {
public:
  FactManager(const AnalysisDeclContext &AC, const CFG &Cfg,
              llvm::BumpPtrAllocator &Alloc)
      : LoanMgr(Alloc), OriginMgr(AC, Alloc), FactAllocator(Alloc) {
    BlockToFacts.resize(Cfg.getNumBlockIDs());
  }

  llvm::ArrayRef<const Fact *> getFacts(const CFGBlock *B) const {
    return BlockToFacts[B->getBlockID()];
  }

  void addBlockFacts(const CFGBlock *B, llvm::ArrayRef<Fact *> NewFacts) {
    if (!NewFacts.empty())
      BlockToFacts[B->getBlockID()].assign(NewFacts.begin(), NewFacts.end());
  }

  void appendBlockFact(const CFGBlock *B, const Fact *F) {
    BlockToFacts[B->getBlockID()].push_back(F);
  }

  template <typename T> llvm::ArrayRef<T> copyArray(llvm::ArrayRef<T> A) {
    T *Mem = FactAllocator.Allocate<T>(A.size());
    std::uninitialized_copy(A.begin(), A.end(), Mem);
    return llvm::ArrayRef<T>(Mem, A.size());
  }

  template <typename FactType, typename... Args>
  FactType *createFact(Args &&...args) {
    FactType *Res = new (FactAllocator) FactType(std::forward<Args>(args)...);
    Res->setID(NextFactID++);
    if constexpr (std::is_same_v<FactType, MovedOriginFact>)
      HasMovedOriginFacts = true;
    return Res;
  }

  /// Whether any MovedOriginFact was created.
  bool hasMovedOriginFacts() const { return HasMovedOriginFacts; }

  void dump(const CFG &Cfg, AnalysisDeclContext &AC,
            const LoanPropagationAnalysis *LPA = nullptr) const;

  /// Retrieves program points that were specially marked in the source code
  /// for testing.
  ///
  /// The analysis recognizes special function calls of the form
  /// `void("__lifetime_test_point_<name>")` as test points. This method returns
  /// a map from the annotation string (<name>) to the corresponding
  /// `ProgramPoint`. This allows test harnesses to query the analysis state at
  /// user-defined locations in the code.
  /// \note This is intended for testing only.
  llvm::StringMap<ProgramPoint> getTestPoints() const;
  /// Retrieves all the facts in the block containing Program Point P.
  /// \note This is intended for testing only.
  llvm::ArrayRef<const Fact *> getBlockContaining(ProgramPoint P) const;
  size_t getBlockID(ProgramPoint P) const;

  unsigned getNumFacts() const { return NextFactID.Value; }

  /// The per-function arena backing the facts, loans and origins.
  llvm::BumpPtrAllocator &getAllocator() { return FactAllocator; }

  /// Returns the origins that are referenced from more than one basic block.
  /// Only those need to survive block boundaries in the dataflow analyses; the
  /// rest are block-local.
  const llvm::BitVector &getPersistentOrigins() const {
    assert(PersistentOrigins.size() == OriginMgr.getNumOrigins() &&
           "persistent origins have not been computed");
    return PersistentOrigins;
  }

  LoanManager &getLoanMgr() { return LoanMgr; }
  const LoanManager &getLoanMgr() const { return LoanMgr; }
  OriginManager &getOriginMgr() { return OriginMgr; }
  const OriginManager &getOriginMgr() const { return OriginMgr; }

  void addCapturedField(const FieldDecl *FD) { CapturedFields.insert(FD); }
  bool isFieldCapturedByLambda(const FieldDecl *FD) const {
    return IsThisCapturedByLambda || CapturedFields.contains(FD);
  }
  void setThisCapturedByLambda() { IsThisCapturedByLambda = true; }

  /// Safe C++ drop check: each origin of a local whose destructor may read
  /// the borrows it holds.
  void addDropCheckOrigin(const VarDecl *VD, OriginID OID) {
    DropCheckOrigins.push_back({VD, OID});
  }
  llvm::ArrayRef<std::pair<const VarDecl *, OriginID>>
  getDropCheckOrigins() const {
    return DropCheckOrigins;
  }

private:
  llvm::SmallVector<std::pair<const VarDecl *, OriginID>, 4> DropCheckOrigins;

  /// Classifies every origin as persistent or block-local. Called by
  /// `FactsGenerator` once all facts and origins have been created.
  void computePersistentOrigins(const CFG &Cfg);

  friend class FactsGenerator;

  FactID NextFactID{0};
  bool HasMovedOriginFacts = false;
  LoanManager LoanMgr;
  OriginManager OriginMgr;
  /// Facts for each CFG block, indexed by block ID.
  llvm::SmallVector<llvm::SmallVector<const Fact *>> BlockToFacts;
  llvm::BumpPtrAllocator &FactAllocator;
  /// Bit vector indexed by origin ID. If set, the origin is referenced from
  /// more than one basic block and must participate in join operations. If
  /// unset, the origin is block-local and can be discarded at block
  /// boundaries.
  ///
  /// Shared by every analysis so that they all agree on which origins cross
  /// block boundaries.
  llvm::BitVector PersistentOrigins;

  /// Set of field declarations that are explicitly or init-captured in any
  /// lambda within the analyzed function.
  llvm::DenseSet<const FieldDecl *> CapturedFields;
  /// Whether the 'this' pointer is captured by any lambda within the analyzed
  /// function. When true, any field of 'this' is considered captured.
  bool IsThisCapturedByLambda = false;
};
} // namespace clang::lifetimes::internal

#endif // LLVM_CLANG_ANALYSIS_ANALYSES_LIFETIMESAFETY_FACTS_H
