//===--- SemaSafeCXX.cpp - Safe C++ (-fsafe-cxx) checks ------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Safe C++ splits the work three ways:
//  - temporal safety (dangling borrows, invalidation by a modifying call) is
//    the lifetime analysis (lib/Analysis/LifetimeSafety), run in its sound
//    Safe C++ mode, with every finding an error;
//  - bounds are hardened libc++ with bounded iterators, trapping at run time;
//  - everything neither can see is banned here: raw memory management,
//    casts, pointer arithmetic, unions, borrowing fields, mutable globals,
//    raw pointers into unchecked library code, escaping by-reference lambdas.
// Code in system headers is trusted, like Rust's std. A function or statement
// marked [[clang::suppress("safe-c")]] (or "safe-cxx") is unchecked.
//
//===----------------------------------------------------------------------===//

#include "SafeCState.h"
#include "SemaSafeCXX.h"
#include "SemaSafeCAsm.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/ParentMap.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/StmtCXX.h"
#include "clang/Analysis/Analyses/ExprMutationAnalyzer.h"
#include "clang/Analysis/Analyses/LifetimeSafety/LifetimeAnnotations.h"
#include "clang/Analysis/Analyses/PostOrderCFGView.h"
#include "clang/Analysis/AnalysisDeclContext.h"
#include "clang/Analysis/CFG.h"
#include "clang/Analysis/FlowSensitive/DataflowWorklist.h"
#include "clang/Basic/CharInfo.h"
#include "clang/Basic/DiagnosticLex.h"
#include "clang/Basic/DiagnosticSema.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Sema/Lookup.h"
#include "clang/Sema/SafeCXXCode.h"
#include "clang/Sema/Sema.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/ADT/StringSwitch.h"
#include <variant>

using namespace clang;

// Lifetime-safety findings Safe C++ makes into errors.
static const unsigned SafeCXXFindings[] = {
    diag::warn_lifetime_safety_use_after_scope,
    diag::warn_lifetime_safety_use_after_scope_moved,
    diag::warn_lifetime_safety_use_after_free,
    diag::warn_lifetime_safety_return_stack_addr,
    diag::warn_lifetime_safety_return_stack_addr_moved,
    diag::warn_lifetime_safety_invalidation,
    diag::warn_lifetime_safety_invalidated_field,
    diag::warn_lifetime_safety_invalidated_global,
    diag::warn_lifetime_safety_dangling_field,
    diag::warn_lifetime_safety_dangling_field_moved,
    diag::warn_lifetime_safety_dangling_field_lambda_capture,
    diag::warn_lifetime_safety_dangling_global,
    diag::warn_lifetime_safety_dangling_global_moved,
    diag::warn_lifetime_safety_dangling_global_in_main,
    diag::warn_lifetime_safety_capture_by_violation,
    diag::warn_lifetime_safety_noescape_escapes,
    diag::warn_lifetime_safety_inapplicable_lifetimebound,
    diag::warn_lifetime_safety_field_origin_escape,
    diag::warn_lifetime_safety_destructor_use_after_scope,
    diag::warn_lifetime_safety_destructor_use_after_invalidation,
    // A result that borrows from a parameter the declaration does not name.
    diag::warn_lifetime_safety_intra_tu_param_suggestion,
    diag::warn_lifetime_safety_cross_tu_param_suggestion,
    diag::warn_lifetime_safety_intra_tu_this_suggestion,
    diag::warn_lifetime_safety_cross_tu_this_suggestion,
    // Not the older statement-level return checks: they take a view
    // parameter's target for the parameter itself; the lifetime analysis
    // checks returns soundly.
};

bool clang::isSafeCXXDiag(unsigned ID) {
  return ID == diag::err_safe_cxx_banned || ID == diag::err_safe_cxx_rule ||
         ID == diag::err_safe_cxx_unchecked_kind ||
         ID == diag::err_safe_cxx_use_after_move ||
         llvm::is_contained(SafeCXXFindings, ID);
}

void clang::SafeCXXInitialize(Sema &S) {
  // Set as user mappings after the command line is processed, so -Wno-...
  // cannot turn a finding back into a warning or off.
  // Left out on purpose: lifetimebound_violation, inapplicable and misplaced
  // lifetimebound only flag annotations that claim more than the body does,
  // which errs on the safe side.

  DiagnosticsEngine &D = S.getDiagnostics();
  // -w drops warnings even when they are mapped to errors.
  D.setIgnoreAllWarnings(false);
  for (unsigned ID : SafeCXXFindings)
    D.setSeverity(ID, diag::Severity::Error, SourceLocation());
  // Undefining or redefining the predefined hardening macros turns bounds
  // checks off.
  D.setSeverityForGroup(diag::Flavor::WarningOrError, "final-macro",
                        diag::Severity::Error);
  // A format string that does not match its arguments reads the wrong memory.
  D.setSeverityForGroup(diag::Flavor::WarningOrError, "format",
                        diag::Severity::Error);
}

static bool isSuppressed(const Attr *A) {
  if (const auto *SA = dyn_cast<SuppressAttr>(A))
    for (StringRef Id : SA->diagnosticIdentifiers())
      if (Id == "safe-c" || Id == "safe-cxx")
        return true;
  return false;
}

static bool isSuppressed(const Decl *D) {
  return lifetimes::isSafeCXXUnsafeDecl(D);
}

static bool isTrusted(Sema &S, SourceLocation Loc) {
  return Loc.isInvalid() || S.getSourceManager().isInSystemHeader(
                                S.getSourceManager().getExpansionLoc(Loc));
}

namespace {
struct RuleText {
  unsigned Num;
  SafetyRule Safety; // Here so that a code that names no rule does not build.
  const char *Error;
  const char *Notes;
};
const RuleText RuleTexts[] = {
#define SCX(Num, Safety, Name, Error, Notes)                                   \
  {Num, SafetyRule::Safety, Error, Notes},
#include "clang/Sema/SafeCXXErrors.def"
};
} // namespace
using Rule = SafeCXXRule;

std::string clang::safeCXXCode(SafeCXXRule R) {
  std::string N = std::to_string(RuleTexts[unsigned(R)].Num);
  return "SCX" + std::string(N.size() < 4 ? 4 - N.size() : 0, '0') + N;
}

static std::optional<Rule> sharedDiagRule(unsigned ID, StringRef Group) {
  switch (ID) {
  case diag::warn_lifetime_safety_use_after_free:
  case diag::warn_lifetime_safety_invalidation:
  case diag::warn_lifetime_safety_invalidated_field:
  case diag::warn_lifetime_safety_invalidated_global:
  case diag::warn_lifetime_safety_destructor_use_after_invalidation:
    return Rule::CallChangesBorrowed;
  case diag::err_safe_cxx_pragma_diagnostic:
  case diag::err_safe_c_self_declared_system_header:
    return Rule::TrustAttribute;
  case diag::warn_impcast_literal_float_to_integer_out_of_range:
    return Rule::UndefinedArithmetic;
  }
  if (Group.starts_with("lifetime-safety") || Group.starts_with("dangling") ||
      Group.starts_with("return-stack-address"))
    return Rule::BorrowOutlives;
  if (Group.contains("uninitialized"))
    return Rule::ReadBeforeSet;
  if (Group.starts_with("format"))
    return Rule::FormatString;
  if (Group == "final-macro" || Group == "safe-c-escape")
    return Rule::TrustAttribute;
  if (Group == "division-by-zero" || Group == "shift-count-overflow")
    return Rule::UndefinedArithmetic;
  if (Group == "return-type" || Group == "invalid-noreturn")
    return Rule::MissingReturn;
  if (Group.starts_with("nullability-safety") || Group == "null-dereference")
    return Rule::MayBeNull;
  return std::nullopt;
}

std::string clang::safeCXXDiagCode(DiagnosticIDs &IDs, unsigned ID) {
  std::optional<Rule> R = sharedDiagRule(ID, IDs.getWarningOptionForDiag(ID));
  return R ? safeCXXCode(*R) : "";
}

// A refusal whose text is built from the code at hand, under rule R.
static void ban(Sema &S, Rule R, SourceLocation Loc, StringRef What,
                StringRef Fix) {
  S.Diag(Loc, diag::err_safe_cxx_banned) << What << Fix << safeCXXCode(R);
}

// %0 to %9 in a rule's text are the call site's arguments.
static std::string fillRule(StringRef T, ArrayRef<std::string> Args) {
  std::string Out;
  for (size_t I = 0; I < T.size(); ++I) {
    if (T[I] == '%' && I + 1 < T.size() && isDigit(T[I + 1])) {
      unsigned N = T[++I] - '0';
      assert(N < Args.size() && "rule text names a missing argument");
      if (N < Args.size())
        Out += Args[N];
      continue;
    }
    Out += T[I];
  }
  return Out;
}

void clang::SafeCXXRefuse(Sema &S, SourceLocation Loc, SafeCXXRule R,
                          ArrayRef<std::string> Args,
                          ArrayRef<SourceLocation> NoteLocs) {
  const RuleText &T = RuleTexts[unsigned(R)];
  std::string Code = safeCXXCode(R);
  std::string Text = fillRule(T.Error, Args);
  // The same refusal at the same place says nothing new ('T&&... values' is
  // one parameter per argument, all written at one place).
  if (!S.safeC()
           .SafeCXXRefused
           .insert(std::to_string(Loc.getRawEncoding()) + Code + Text)
           .second)
    return;
  S.Diag(Loc, diag::err_safe_cxx_rule) << Text << Code;
  SmallVector<StringRef, 4> Notes;
  StringRef(T.Notes).split(Notes, '\n', -1, /*KeepEmpty=*/false);
  bool First = true;
  for (unsigned I = 0; I < Notes.size(); ++I) {
    StringRef N = Notes[I];
    // "?2 text" is shown only when argument 2 is given, "!2 text" only when
    // it is empty: a fix built from the code, or its generic form.
    if (N.size() > 3 && (N[0] == '?' || N[0] == '!') && isDigit(N[1]) &&
        N[2] == ' ') {
      unsigned A = N[1] - '0';
      bool Given = A < Args.size() && !Args[A].empty();
      if (Given != (N[0] == '?'))
        continue;
      N = N.drop_front(3);
    }
    // The first fix shown does not start with "or".
    if (First)
      N.consume_front("or ");
    First = false;
    SourceLocation L = I < NoteLocs.size() && NoteLocs[I].isValid()
                           ? NoteLocs[I]
                           : Loc;
    S.Diag(L, diag::note_safe_cxx_fix) << fillRule(N, Args);
  }
}

static void refuse(Sema &S, SourceLocation Loc, Rule R,
                   ArrayRef<std::string> Args = {},
                   ArrayRef<SourceLocation> NoteLocs = {}) {
  SafeCXXRefuse(S, Loc, R, Args, NoteLocs);
}

// The source text of E, quoted, when it is short and not from a macro;
// otherwise Else.
static std::string quoted(Sema &S, const Expr *E, StringRef Else) {
  if (!E || E->getBeginLoc().isMacroID() || E->getEndLoc().isMacroID())
    return Else.str();
  StringRef T = Lexer::getSourceText(
      CharSourceRange::getTokenRange(E->getSourceRange()),
      S.getSourceManager(), S.getLangOpts());
  if (T.empty() || T.size() > 40 || T.contains('\n'))
    return Else.str();
  return ("'" + T + "'").str();
}

// The name a diagnostic shows for D.
static std::string nameOf(const NamedDecl *D) {
  return D ? D->getNameAsString() : std::string();
}

using lifetimes::isInStd;

// A name reserved to the implementation ([lex.name]: __x or _X): one the
// library gives its own internals.
static bool isReservedName(StringRef N) {
  return N.starts_with("__") ||
         (N.size() > 1 && N[0] == '_' && isUppercase(N[1]));
}

// The name a library function is called by: std::ranges::sort and
// std::views::counted are objects, called through their class's operator().
static StringRef calledName(const FunctionDecl *FD) {
  return lifetimes::getLibraryCallName(FD);
}

static StringRef stdRecordName(const CXXRecordDecl *RD);
// std::condition_variable waits on a std::unique_lock<std::mutex>, _any on
// any lock; the monitor rules hold the same for both.
static bool isConditionVariable(const CXXRecordDecl *RD) {
  StringRef N = stdRecordName(RD);
  return N == "condition_variable" || N == "condition_variable_any";
}

// std::execution::seq, par, par_unseq, unseq: their types live in namespace
// std::execution (libc++: std::__1::execution).
static bool isExecutionPolicy(QualType T) {
  const auto *RD = T.getNonReferenceType()->getAsCXXRecordDecl();
  if (!RD || !isInStd(RD))
    return false;
  for (const DeclContext *DC = RD->getDeclContext(); DC; DC = DC->getParent())
    if (const auto *NS = dyn_cast<NamespaceDecl>(DC);
        NS && NS->getIdentifier() && NS->getName() == "execution")
      return true;
  return false;
}

// Library functions that call a by-reference lambda before they return.
static bool callsArgumentSynchronously(const FunctionDecl *FD) {
  // A wait's predicate runs inside the wait, with the lock held.
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
      MD && MD->getParent()->isInStdNamespace() &&
      MD->getParent()->getIdentifier() && isConditionVariable(MD->getParent()))
    return true;
  // std::ranges::count_if is a function object; its call operator runs the
  // lambda the same way.
  StringRef Name;
  if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
      MD && MD->getOverloadedOperator() == OO_Call && isInStd(MD->getParent()))
    Name = calledName(MD);
  if (Name.empty()) {
    if (!FD || !FD->isInStdNamespace() || !FD->getIdentifier())
      return false;
    Name = FD->getName();
  }
  static const llvm::StringSet<> Names = {
      "sort",           "stable_sort",    "partial_sort",   "nth_element",
      "for_each",       "for_each_n",     "find_if",        "find_if_not",
      "count_if",       "any_of",         "all_of",         "none_of",
      "transform",      "accumulate",     "reduce",         "remove_if",
      "replace_if",     "copy_if",        "partition",      "stable_partition",
      "generate",       "generate_n",     "min_element",    "max_element",
      "minmax_element", "lower_bound",    "upper_bound",    "equal_range",
      "binary_search",  "adjacent_find",  "unique",         "is_sorted",
      "mismatch",       "equal",          "inner_product",  "transform_reduce",
      "erase_if",       "is_partitioned", "partition_point",
      // On the library list too; each calls the callable only before it
      // returns and keeps no copy.
      "find_end", "find_first_of", "is_permutation", "make_heap", "is_heap",
      "is_sorted_until", "remove_copy_if", "replace_copy_if", "unique_copy",
      "merge", "set_union", "set_intersection", "set_difference",
      "set_symmetric_difference", "lexicographical_compare", "includes",
      "fold_left", "min", "max", "minmax", "clamp", "visit"};
  return Names.contains(Name);
}

static bool isStdMethod(const CXXMethodDecl *MD, StringRef Name) {
  return MD && MD->getIdentifier() && MD->getName() == Name &&
         MD->getParent()->isInStdNamespace();
}

// A pointer the library can rely on: a string literal or a std::string's
// c_str(), both NUL-terminated.
// main's argv, named in main: 'int main(int argc, char *argv[])'. The
// standard gives it argc entries, each a terminated string that lives as long
// as the program, so argv[i] is a C string; CodeGen checks i against argc.
static bool isMainArgv(const Expr *E) {
  const auto *DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts());
  const auto *P = DRE ? dyn_cast<ParmVarDecl>(DRE->getDecl()) : nullptr;
  const auto *FD =
      P ? dyn_cast<FunctionDecl>(P->getDeclContext()) : nullptr;
  return FD && FD->isMain() && FD->getNumParams() >= 2 &&
         P->getFunctionScopeIndex() == 1 &&
         FD->getParamDecl(0)->getType()->isIntegerType();
}
static bool isMainArgvIndex(const Expr *E) {
  const auto *AS = dyn_cast<ArraySubscriptExpr>(E->IgnoreParenImpCasts());
  return AS && isMainArgv(AS->getBase());
}

// A named string constant: a variable with static storage initialized from a
// string literal, either a pointer to it or a char array copied from it.
// Immutable, never freed, contents known: as good as the literal. constexpr
// covers both forms. Without constexpr only a pointer that is itself const
// ('const char* const k = "..."') qualifies: it cannot be reassigned, and a
// literal initializer is constant initialization, so no code sees it before
// it holds the literal. A local array is on the stack, a non-const pointer can
// be set to anything later, and 'char* const' would let the literal be
// written, so those stay refused.
static bool isStringConstantVar(const VarDecl *VD) {
  if (!VD || VD->getStorageDuration() != SD_Static)
    return false;
  QualType T = VD->getType();
  if (const auto *PT = T->getAs<PointerType>()) {
    if (!PT->getPointeeType().isConstQualified())
      return false;
    if (!VD->isConstexpr() && !T.isConstQualified())
      return false;
  } else if (!T->isArrayType() || !VD->isConstexpr()) {
    return false;
  }
  const Expr *Init = VD->getAnyInitializer();
  return Init && isa<StringLiteral>(Init->IgnoreParenImpCasts()) &&
         Init->isConstantInitializer(VD->getASTContext(), false);
}
static bool isStringConstant(const Expr *E) {
  const auto *DRE = dyn_cast<DeclRefExpr>(E);
  return DRE && isStringConstantVar(dyn_cast<VarDecl>(DRE->getDecl()));
}

static bool isStaticConstTableVar(const VarDecl *VD);
static bool isIndeterminateByDefault(QualType T);
// Whether a variable with this initializer starts as whatever was in memory:
// nothing written, or a call to a constructor that sets nothing.
static bool startsUnset(const Expr *Init) {
  if (!Init)
    return true;
  const auto *CE = dyn_cast<CXXConstructExpr>(Init->IgnoreImplicit());
  return CE && CE->getNumArgs() == 0 && !CE->requiresZeroInitialization() &&
         !CE->isListInitialization() && !CE->getConstructor()->isUserProvided();
}
static bool containsBorrow(QualType T) {
  return lifetimes::containsSafeCXXBorrow(T);
}
static bool viewPointsAtConst(QualType T) {
  return lifetimes::isSafeCXXReadOnlyView(T);
}

// A read of a const table: an array of numbers with static storage and a
// known bound, named directly ('hexDigits[i]'). It is never freed and never
// written. A constant index must be inside the bound; a run-time one is checked
// against it by CodeGen (EmitArraySubscriptExpr), which traps. A local array,
// a non-const one, a pointer the array decayed to, and a row of a 2-D table
// stay refused. Returns the table's type when the shape fits, whatever the
// index; constTableIndexFits then says whether the index is allowed.
static const ConstantArrayType *constTable(const ArraySubscriptExpr *E,
                                           ASTContext &Ctx) {
  const auto *Decay = dyn_cast<ImplicitCastExpr>(E->getBase()->IgnoreParens());
  if (!Decay || Decay->getCastKind() != CK_ArrayToPointerDecay)
    return nullptr;
  const Expr *Arr = Decay->getSubExpr()->IgnoreParens();
  const auto *DRE = dyn_cast<DeclRefExpr>(Arr);
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  if (!VD || VD->getStorageDuration() != SD_Static)
    return nullptr;
  const ConstantArrayType *AT = Ctx.getAsConstantArrayType(Arr->getType());
  if (!AT)
    return nullptr;
  QualType Elt = AT->getElementType();
  if (!Elt.isConstQualified() || Elt.isVolatileQualified())
    return nullptr;
  if (Elt->isArithmeticType() || Elt->isEnumeralType())
    return AT;
  // A row of a table of structs is as fixed as a number when nothing in it
  // can change and whatever it points at was checked to be a static const
  // table too.
  const auto *RD = Elt->getAsCXXRecordDecl();
  if (!RD || RD->isUnion() || !RD->hasDefinition() || RD->hasMutableFields())
    return nullptr;
  if (containsBorrow(Elt) && !isStaticConstTableVar(VD))
    return nullptr;
  return AT;
}
static bool constTableIndexFits(const ArraySubscriptExpr *E,
                                const ConstantArrayType *AT, ASTContext &Ctx) {
  // A dependent index is judged in each instantiation; CodeGen checks it
  // against the bound either way.
  const Expr *Idx = E->getIdx();
  if (Idx->isValueDependent())
    return true;
  if (std::optional<llvm::APSInt> I = Idx->getIntegerConstantExpr(Ctx))
    return !I->isNegative() && I->getActiveBits() <= 64 &&
           I->getZExtValue() < AT->getZExtSize();
  return true;
}

// A const char array of any storage, initialized from a string literal and
// named directly ('const char buf[] = "hi"; std::string s(buf);'). The literal
// fits in the bound, so the terminator is inside the array, and const keeps it
// there. The pointer borrows the array like any decay; the lifetime analysis
// ends it with the array's scope.
static bool isStringLiteralArray(const Expr *E) {
  const auto *Decay = dyn_cast<ImplicitCastExpr>(E->IgnoreParens());
  if (!Decay || Decay->getCastKind() != CK_ArrayToPointerDecay)
    return false;
  const auto *DRE = dyn_cast<DeclRefExpr>(Decay->getSubExpr()->IgnoreParens());
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  if (!VD || isa<ParmVarDecl>(VD) || !isa<ConstantArrayType>(VD->getType()))
    return false;
  QualType Elt = cast<ConstantArrayType>(VD->getType())->getElementType();
  if (!Elt.isConstQualified() || Elt.isVolatileQualified())
    return false;
  const Expr *Init = VD->getInit();
  return Init && isa<StringLiteral>(Init->IgnoreParenImpCasts());
}

static bool isSourceLocationName(const CXXMemberCallExpr *MC) {
  return lifetimes::isSourceLocationStaticName(MC->getMethodDecl());
}

// C strings the function being checked holds in locals, found by BanVisitor
// before it reaches their uses (it visits a statement before its parts) and
// forgotten when it finishes: uses of an if condition variable set from
// std::getenv inside the if's first branch, and of a range-for variable over
// main's argv; the loop iterator of such a range-for (whose *it is argv[i]);
// and local spans of main's argv, whose elements are argv[i].
static llvm::SmallPtrSet<const Expr *, 8> CStringUses;
static llvm::SmallPtrSet<const VarDecl *, 4> ArgvIterVars, ArgvSpanVars;

static bool isArgvElement(const Expr *E) {
  if (const auto *UO = dyn_cast<UnaryOperator>(E);
      UO && UO->getOpcode() == UO_Deref) {
    const auto *DRE =
        dyn_cast<DeclRefExpr>(UO->getSubExpr()->IgnoreParenImpCasts());
    const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    return VD && ArgvIterVars.contains(VD);
  }
  auto OC = lifetimes::getSafeCXXCall(E);
  if (!OC || OC->getNumArgs() < 1 ||
      (OC->getOperator() != OO_Subscript && OC->getOperator() != OO_Star))
    return false;
  const auto *DRE = dyn_cast<DeclRefExpr>(OC->getArg(0)->IgnoreParenImpCasts());
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  return VD && (OC->getOperator() == OO_Subscript ? ArgvSpanVars.contains(VD)
                                                  : ArgvIterVars.contains(VD));
}

// A char array bound by reference (path(const Source &)) that ends in a
// terminator: a string literal, or a const array initialized from one.
static bool isTerminatedArray(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  if (isa<StringLiteral>(E))
    return true;
  const auto *DRE = dyn_cast<DeclRefExpr>(E);
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  if (!VD || isa<ParmVarDecl>(VD) || !isa<ConstantArrayType>(VD->getType()))
    return false;
  QualType Elt = cast<ConstantArrayType>(VD->getType())->getElementType();
  const Expr *Init = VD->getInit();
  return Elt.isConstQualified() && !Elt.isVolatileQualified() && Init &&
         isa<StringLiteral>(Init->IgnoreParenImpCasts());
}

static bool isTerminatedString(const Expr *E) {
  if (isStringLiteralArray(E))
    return true;
  E = E->IgnoreParenImpCasts();
  if (isMainArgvIndex(E) || CStringUses.contains(E) || isArgvElement(E))
    return true;
  if (isa<StringLiteral, PredefinedExpr>(E) || isStringConstant(E))
    return true;
  if (const auto *CO = dyn_cast<ConditionalOperator>(E))
    return isTerminatedString(CO->getTrueExpr()) &&
           isTerminatedString(CO->getFalseExpr());
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E))
    return isStdMethod(MC->getMethodDecl(), "c_str") ||
           isStdMethod(MC->getMethodDecl(), "what") || isSourceLocationName(MC);
  return false;
}

static bool isStdUtilityThatIgnoresRanges(const FunctionDecl *FD) {
  StringRef N = calledName(FD);
  if (isa<CXXMethodDecl>(FD))
    return false;
  if (FD->getNumParams() == 1)
    return N == "move" || N == "forward" || N == "as_const";
  return FD->getNumParams() == 2 && (N == "swap" || N == "exchange");
}

// A [[gsl::Pointer]] class (or API notes SafeCXXKind: view) declared in a
// system header outside std: vouched for by its author like an owner class.
static bool isSystemViewClass(const CXXRecordDecl *RD) {
  return lifetimes::isSafeCXXViewClass(RD) &&
         RD->getASTContext().getSourceManager().isInSystemHeader(
             RD->getLocation());
}

static bool isSystemVouchedClass(const CXXRecordDecl *RD) {
  return lifetimes::isSafeCXXSystemOwnerClass(RD) || isSystemViewClass(RD) ||
         lifetimes::isSafeCXXLibraryClass(RD);
}

// A free function of a trusted container library (hxswap(a, b) on two
// hxvectors): trusted like the class it works on. One taking a raw pointer
// stays refused, as its range could be anything (hxsort(a.begin(), b.end())).
static bool isOwnerLibraryFunction(const FunctionDecl *FD) {
  if (isa<CXXMethodDecl>(FD) || isInStd(FD) || FD->isExternC() ||
      FD->getReturnType()->isPointerType())
    return false;
  bool TakesOwner = false;
  for (const ParmVarDecl *P : FD->parameters()) {
    QualType T = P->getType().getNonReferenceType();
    if (T->isPointerType() || T->isArrayType())
      return false;
    TakesOwner |= isSystemVouchedClass(T->getAsCXXRecordDecl());
  }
  return TakesOwner;
}

// A class of safe-cxx-std (namespace safe at global scope) named Name.
static bool isSafeStdClass(const CXXRecordDecl *RD, StringRef Name) {
  if (!RD || !RD->getIdentifier() || RD->getName() != Name)
    return false;
  const auto *NS = dyn_cast<NamespaceDecl>(RD->getDeclContext());
  return NS && NS->getIdentifier() && NS->getName() == "safe" &&
         NS->getDeclContext()->getRedeclContext()->isTranslationUnit();
}

static StringRef stdRecordName(const CXXRecordDecl *RD) {
  return lifetimes::getSafeCXXStdRecordName(RD);
}
static StringRef stdRecordName(QualType T) {
  return stdRecordName(T.getNonReferenceType()->getAsCXXRecordDecl());
}

// m.insert(...), try_emplace, emplace and insert_or_assign return a
// pair<iterator, bool>, a class holding a borrow, which is refused whether
// it is kept whole, bound by parts or read through .first. The bool alone
// owns nothing, so name the rewrite that keeps it and finds the element
// again. Empty when E is not such a call.
static std::string insertResultHint(Sema &S, const Expr *E) {
  if (!E)
    return {};
  const auto *MC =
      dyn_cast<CXXMemberCallExpr>(E->IgnoreUnlessSpelledInSource());
  const CXXMethodDecl *MD = MC ? MC->getMethodDecl() : nullptr;
  if (!MD || !MD->getIdentifier() || !lifetimes::isInStd(MD) ||
      !llvm::is_contained({"insert", "try_emplace", "emplace",
                           "insert_or_assign"},
                          MD->getName()) ||
      stdRecordName(MC->getType()) != "pair")
    return {};
  StringRef Call;
  if (!MC->getBeginLoc().isMacroID() && !MC->getEndLoc().isMacroID())
    Call = Lexer::getSourceText(
        CharSourceRange::getTokenRange(MC->getSourceRange()),
        S.getSourceManager(), S.getLangOpts());
  if (Call.empty())
    return "keep only the bool from .second and look the element up "
           "afterwards with find";
  return ("keep only the bool: write 'bool inserted = " + Call +
          ".second;' instead, and look the element up afterwards with find")
      .str();
}

static bool hasIntegerDurationRep(QualType T) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T.getNonReferenceType()->getAsCXXRecordDecl());
  if (!CTSD || stdRecordName(CTSD) != "duration" ||
      CTSD->getTemplateArgs().size() == 0 ||
      CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
    return false;
  QualType Rep = CTSD->getTemplateArgs()[0].getAsType();
  return Rep->isIntegerType() && !Rep->isBooleanType();
}

// duration_cast<seconds>(ms): integer to integer truncates toward zero. A
// floating-point count out of the integer's range would be undefined.
static bool isIntegerDurationCast(const FunctionDecl *FD) {
  return FD->getNumParams() == 1 &&
         hasIntegerDurationRep(FD->getReturnType()) &&
         hasIntegerDurationRep(FD->getParamDecl(0)->getType());
}

// A class whose range protocol is one standard container field's, as in
// 'auto begin() { return v_.begin(); }': every member begin, end, size, data
// (and their c/r/s forms) it has is checked code returning the same-named
// call on one field, with no parameters and no virtual dispatch, and no
// free function of those names could be found for it instead. A library
// algorithm then sees exactly the field's range. Bases are refused: their
// members are not looked at.
static const char *const RangeMemberNames[] = {
    "begin", "end",  "cbegin", "cend", "rbegin", "rend", "crbegin",
    "crend", "size", "ssize",  "data", "cdata",  "empty"};

static bool forwardsOneMemberRange(const CXXRecordDecl *RD) {
  if (!RD->hasDefinition() || RD->getNumBases() || RD->getNumVBases() ||
      RD->hasFriends())
    return false;
  const FieldDecl *Field = nullptr;
  for (const char *N : RangeMemberNames) {
    DeclarationName DN = &RD->getASTContext().Idents.get(N);
    auto Found = RD->lookup(DN);
    if (Found.empty()) {
      // Without the member, std::ranges looks for a free function by ADL.
      const DeclContext *NS = RD->getEnclosingNamespaceContext();
      if (!NS->lookup(DN).empty())
        return false;
      continue;
    }
    for (const NamedDecl *ND : Found) {
      const auto *MD = dyn_cast<CXXMethodDecl>(ND);
      if (!MD || MD->isVirtual() || MD->getNumParams() || isSuppressed(MD))
        return false;
      const FunctionDecl *Def = MD->getDefinition();
      if (!Def)
        if (const FunctionDecl *P = MD->getTemplateInstantiationPattern())
          Def = P->getDefinition();
      const auto *Body =
          Def ? dyn_cast_or_null<CompoundStmt>(Def->getBody()) : nullptr;
      const auto *Ret = Body && Body->size() == 1
                            ? dyn_cast<ReturnStmt>(Body->body_front())
                            : nullptr;
      const auto *Call =
          Ret && Ret->getRetValue()
              ? dyn_cast<CXXMemberCallExpr>(
                    Ret->getRetValue()->IgnoreImplicit()->IgnoreParenImpCasts())
              : nullptr;
      const auto *Callee = Call ? Call->getMethodDecl() : nullptr;
      const auto *Base =
          Call ? dyn_cast<MemberExpr>(
                     Call->getImplicitObjectArgument()->IgnoreParenImpCasts())
               : nullptr;
      const auto *F =
          Base ? dyn_cast<FieldDecl>(Base->getMemberDecl()) : nullptr;
      if (!Callee || !Callee->getIdentifier() || Callee->getName() != N ||
          Call->getNumArgs() || !F || F->getParent() != RD ||
          !isa<CXXThisExpr>(Base->getBase()->IgnoreParenImpCasts()) ||
          stdRecordName(F->getType()).empty() || (Field && Field != F))
        return false;
      Field = F;
    }
  }
  return Field;
}

static bool declaresRangeMember(const CXXRecordDecl *RD) {
  return llvm::any_of(RD->decls(), [](const Decl *D) {
    const auto *ND = dyn_cast<NamedDecl>(D);
    return ND && ND->getIdentifier() &&
           llvm::any_of(RangeMemberNames,
                        [&](const char *N) { return ND->getName() == N; });
  });
}

// A range consumer (a range-for loop, a library function given a range) walks
// from what begin() returns until it equals what end() returns, so both must
// come from one container. Callees are the begin and end functions it calls
// on an object of class RD. They do when RD forwards its whole range protocol
// to one field, or when all are the library's own functions of one class (or
// namespace) and RD is that class or derives from it without declaring a
// range member that would be called instead. A null callee (one we could not
// resolve) fails.
static bool rangeOfOneContainer(const CXXRecordDecl *RD,
                                ArrayRef<const FunctionDecl *> Callees) {
  if (Callees.empty() || llvm::is_contained(Callees, nullptr))
    return false;
  if (forwardsOneMemberRange(RD) &&
      llvm::all_of(Callees, [&](const FunctionDecl *F) {
        const auto *MD = dyn_cast<CXXMethodDecl>(F);
        return MD && declaresSameEntity(MD->getParent(), RD);
      }))
    return true;
  const DeclContext *Owner = nullptr;
  for (const FunctionDecl *F : Callees) {
    const DeclContext *DC =
        F->getDeclContext()->getRedeclContext()->getPrimaryContext();
    if (!isInStd(F) || (Owner && Owner != DC))
      return false;
    Owner = DC;
  }
  auto Redeclares = [](const CXXRecordDecl *C) {
    return !isInStd(C) && declaresRangeMember(C);
  };
  return !Redeclares(RD) && RD->forallBases([&](const CXXRecordDecl *B) {
    return !Redeclares(B);
  });
}

// The begin and end functions std::ranges::begin and end may call on an lvalue
// of class RD: its members, and free functions found by argument-dependent
// lookup (taken together, as either can be chosen). The library's own free
// functions are left out: they call the members. Empty when RD is no range.
static SmallVector<const FunctionDecl *, 4>
rangeAccessCallees(Sema &S, const CXXRecordDecl *RD, SourceLocation Loc) {
  SmallVector<const FunctionDecl *, 4> Out;
  OpaqueValueExpr Obj(Loc, S.Context.getCanonicalTagType(RD), VK_LValue);
  Expr *Args[] = {&Obj};
  for (const char *N : {"begin", "end"}) {
    DeclarationName DN = &S.Context.Idents.get(N);
    LookupResult R(S, DN, Loc, Sema::LookupMemberName);
    S.LookupQualifiedName(R, const_cast<CXXRecordDecl *>(RD));
    for (const NamedDecl *ND : R)
      if (const FunctionDecl *F = ND->getUnderlyingDecl()->getAsFunction())
        Out.push_back(F);
    ADLResult Found;
    S.ArgumentDependentLookup(DN, Loc, Args, Found);
    for (const NamedDecl *ND : Found) {
      const FunctionDecl *F = ND->getAsFunction();
      if (!F || isInStd(F))
        continue;
      // One whose first parameter cannot take RD is never called.
      if (!isa<FunctionTemplateDecl>(ND)) {
        const CXXRecordDecl *P = F->getNumParams() ? F->getParamDecl(0)
                                                         ->getType()
                                                         .getNonReferenceType()
                                                         ->getAsCXXRecordDecl()
                                                   : nullptr;
        if (!P || !(declaresSameEntity(P, RD) || RD->isDerivedFrom(P)))
          continue;
      }
      Out.push_back(F);
    }
  }
  return Out;
}

// The checker trusts std and reserved-name namespaces (__x, _X) as the
// library by their names. Checked code that declares there would be trusted
// too: a class in namespace __mine, or a std::vector<My> specialization whose
// begin() and end() return two members'. Refused, except specializations of
// the templates the standard lets a program customize for its own types (and
// their members).
static bool isCustomizableStdTemplate(const NamedDecl *TD) {
  static const llvm::StringSet<> Customizable = {"hash",
                                                 "formatter",
                                                 "tuple_size",
                                                 "tuple_element",
                                                 "common_type",
                                                 "basic_common_reference",
                                                 "is_error_code_enum",
                                                 "is_error_condition_enum"};
  return TD && TD->getIdentifier() && Customizable.contains(TD->getName());
}

static void banPosingAsLibrary(Sema &S, const Decl *D) {
  if (isTrusted(S, D->getLocation()) || isSuppressed(D))
    return;
  for (const DeclContext *DC = D->getDeclContext(); DC; DC = DC->getParent()) {
    // A member of an allowed specialization is checked with it.
    if (const auto *Spec = dyn_cast<ClassTemplateSpecializationDecl>(DC);
        Spec && isCustomizableStdTemplate(Spec->getSpecializedTemplate()))
      return;
    if (DC->isStdNamespace()) {
      // Anything else declared in std: an overload of a library function, a
      // class of our own, or a variable template specialization such as
      // ranges::enable_borrowed_range<My>. The checker would take each as
      // the library's; the class specializations are judged below.
      if (!isa<ClassTemplateSpecializationDecl>(D))
        refuse(S, D->getLocation(), Rule::DeclarationNamespaceStd);
      break;
    }
    if (const auto *NS = dyn_cast<NamespaceDecl>(DC);
        NS && NS->getIdentifier() && isReservedName(NS->getName()) &&
        !isInStd(NS)) {
      refuse(S, D->getLocation(), Rule::DeclarationReservedNameNamespace);
      return;
    }
  }
  // An explicit or partial specialization; an instantiation of one written
  // here was refused with it.
  const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(D);
  if (!CTSD || !isInStd(CTSD->getSpecializedTemplate()) ||
      (!isa<ClassTemplatePartialSpecializationDecl>(CTSD) &&
       CTSD->getSpecializationKind() != TSK_ExplicitSpecialization))
    return;
  if (!isCustomizableStdTemplate(CTSD->getSpecializedTemplate()))
    refuse(S, D->getLocation(), Rule::SpecializationLibraryClassTemplate);
}

static void banSplitRange(Sema &S, SourceLocation Loc) {
  refuse(S, Loc, Rule::RangeMembersSplit);
}

// std::string_view(arr, len) where arr is an array of known bound and len a
// constant no larger than that bound: the view stays inside the array. Only
// in an instantiation, where a template's N - 1 is a number.
static bool isArrayPrefixView(const FunctionDecl *FD,
                              ArrayRef<const Expr *> Args, unsigned I) {
  const auto *CD = dyn_cast<CXXConstructorDecl>(FD);
  if (!CD || stdRecordName(CD->getParent()) != "basic_string_view" ||
      Args.size() != 2 || I != 0)
    return false;
  const auto *Decay = dyn_cast<ImplicitCastExpr>(Args[0]->IgnoreParens());
  if (!Decay || Decay->getCastKind() != CK_ArrayToPointerDecay)
    return false;
  ASTContext &Ctx = FD->getASTContext();
  const auto *AT = Ctx.getAsConstantArrayType(Decay->getSubExpr()->getType());
  const Expr *Len = Args[1];
  if (!AT || Len->isValueDependent() || Len->isTypeDependent())
    return false;
  std::optional<llvm::APSInt> V = Len->getIntegerConstantExpr(Ctx);
  return V && !V->isNegative() &&
         V->getZExtValue() <= AT->getSize().getZExtValue();
}

// A borrow the lifetime analysis follows on its own: a reference, a raw
// pointer, or a view or iterator type.
// An anonymous union directly in an owner class: its inline storage.
static bool isOwnerStorageUnion(const CXXRecordDecl *RD) {
  // By its missing name: clang marks a union anonymous only after the record
  // check has run on it.
  return RD && RD->isUnion() && !RD->getIdentifier() &&
         !RD->getTypedefNameForAnonDecl() &&
         lifetimes::isSafeCXXOwnerClass(
             dyn_cast<CXXRecordDecl>(RD->getDeclContext()));
}

// The owner class a field belongs to, through its storage union; null for a
// field of any other class.
static const CXXRecordDecl *ownerOfField(const FieldDecl *F) {
  const auto *RD = dyn_cast<CXXRecordDecl>(F->getParent());
  if (isOwnerStorageUnion(RD))
    return cast<CXXRecordDecl>(RD->getDeclContext());
  return lifetimes::isSafeCXXOwnerClass(RD) ? RD : nullptr;
}

// Whether T holds an object of a class with lifetime parameters (safe::guard):
// such a class borrows under its parameters even when it is an owner, so a
// field holding one stores a borrow, as a std::unique_lock field does.
static bool
holdsLifetimeParamsClass(QualType T,
                         llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen) {
  T = T.getCanonicalType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return holdsLifetimeParamsClass(AT->getElementType(), Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  // A type that contains itself (a list node's unique_ptr<Node>) is looked
  // at once.
  if (!RD || !Seen.insert(RD->getCanonicalDecl()).second)
    return false;
  if (lifetimes::getLifetimeParams(RD))
    return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          holdsLifetimeParamsClass(A.getAsType(), Seen))
        return true;
  if (stdRecordName(T).empty() && RD->hasDefinition()) {
    for (const FieldDecl *F : RD->fields())
      if (holdsLifetimeParamsClass(F->getType(), Seen))
        return true;
    for (const CXXBaseSpecifier &B : RD->bases())
      if (holdsLifetimeParamsClass(B.getType(), Seen))
        return true;
  }
  return false;
}

// A raw pointer field of an owner class, or a field of its storage union.
static bool isOwnerStorageField(const FieldDecl *F) {
  const auto *RD = dyn_cast<CXXRecordDecl>(F->getParent());
  if (isOwnerStorageUnion(RD))
    return true;
  QualType T = F->getType().getCanonicalType();
  return lifetimes::isSafeCXXOwnerClass(RD) && T->isPointerType() &&
         !T->isFunctionPointerType();
}

// An owner that frees or destroys something itself: a copy the compiler
// writes would leave two objects doing it.
static bool hasRawPointerStorage(const CXXRecordDecl *RD) {
  if (!lifetimes::isSafeCXXOwnerClass(RD))
    return false;
  if (const CXXDestructorDecl *D = RD->getDestructor();
      D && D->isUserProvided())
    return true;
  return llvm::any_of(RD->fields(), [](const FieldDecl *F) {
    return !F->getType()->isRecordType() && isOwnerStorageField(F);
  });
}


// A container of several views that can write elements owning memory is a
// multi-borrow value: the borrow checker keeps its elements disjoint by
// checking every view that enters it (FactsGenerator's
// checkMultiBorrowEntry). One returned by a call the checker cannot follow is
// refused. (A global or static holding a view is refused by
// the rule for statics, so no initializer goes unchecked.)
using lifetimes::holdsSeveralWritableOwningViews;

static void banOverlappingWritableViews(Sema &S, SourceLocation L) {
  refuse(S, L, Rule::ContainerSeveralViewsCanWriteElements);
}

// A std container of views (std::optional<Token>) is tracked as one value
// holding what its elements borrow.
static bool isTrackedBorrow(QualType T) {
  return T->isReferenceType() || lifetimes::isPointerLikeType(T) ||
         !lifetimes::getSafeCXXContainedView(T).isNull();
}

// An object that never changes after it is built: static storage (a
// thread_local goes away with its thread), const all the way down (no mutable
// field), and not volatile. A reference variable is a binding that cannot be
// reseated, so only what it refers to matters.
static bool isImmutableStatic(const VarDecl *VD, bool AllowReference) {
  if (!VD || VD->getStorageDuration() != SD_Static)
    return false;
  QualType T = VD->getType();
  if (T->isReferenceType())
    return AllowReference;
  QualType B = VD->getASTContext().getBaseElementType(T);
  if (!B.isConstQualified() || B.isVolatileQualified())
    return false;
  if (const auto *RD = B->getAsCXXRecordDecl())
    return RD->hasDefinition() && !RD->hasMutableFields();
  return true;
}

static bool constBorrowsAreStatic(const APValue &V, QualType T, ASTContext &Ctx,
                                  llvm::SmallPtrSetImpl<const VarDecl *> &Seen);

// Whether a library global's type holds anything checked code could follow
// to an object nothing tracks: a raw pointer (function pointers too),
// reference, view, iterator or type-erased callable, anywhere in a library
// class's fields and bases or a std class's template arguments. Being const
// does not help: a const pointer still points at a mutable object that any
// library function may resize or free.
static bool
libraryGlobalHoldsBorrow(QualType T,
                         llvm::SmallPtrSetImpl<const CXXRecordDecl *> &Seen,
                         unsigned Depth = 0) {
  if (Depth > 64)
    return true;
  T = T.getCanonicalType();
  if (T->isReferenceType() || T->isPointerType() || T->isMemberPointerType())
    return true;
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return libraryGlobalHoldsBorrow(AT->getElementType(), Seen, Depth + 1);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  if (!Seen.insert(RD->getCanonicalDecl()).second)
    return false;
  if (!RD->hasDefinition() || containsBorrow(T))
    return true;
  StringRef N = stdRecordName(T);
  if (!N.empty()) {
    if (N == "function" || N == "move_only_function" ||
        N == "copyable_function" || N == "function_ref")
      return true;
    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
      for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
        if (A.getKind() == TemplateArgument::Type &&
            libraryGlobalHoldsBorrow(A.getAsType(), Seen, Depth + 1))
          return true;
        if (A.getKind() == TemplateArgument::Pack)
          for (const TemplateArgument &P : A.pack_elements())
            if (P.getKind() == TemplateArgument::Type &&
                libraryGlobalHoldsBorrow(P.getAsType(), Seen, Depth + 1))
              return true;
      }
    return false;
  }
  for (const FieldDecl *F : RD->fields())
    if (libraryGlobalHoldsBorrow(F->getType(), Seen, Depth + 1))
      return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (libraryGlobalHoldsBorrow(B.getType(), Seen, Depth + 1))
      return true;
  return false;
}

// A static const table: an immutable static built at compile time whose
// pointers and references each are null or point into a string literal or
// another such table (Rust's 'static' items holding '&'static' borrows).
// Nothing it reaches can be freed or written, so a read through it can never
// see a dangling or changing object. The definition must be visible: one in
// another file may not have been checked. Tables that point at each other are
// judged together (Seen), which is sound since each is checked in full.
static bool
isStaticConstTableVar(const VarDecl *VD,
                      llvm::SmallPtrSetImpl<const VarDecl *> &Seen) {
  const VarDecl *Def = nullptr;
  if (!VD || !VD->getAnyInitializer(Def) || !isImmutableStatic(Def, true))
    return false;
  if (!Seen.insert(Def->getCanonicalDecl()).second)
    return true;
  // A table built at run time is zero before it is built, and the order
  // statics are built in is not checked.
  if (Def->getInit()->isValueDependent() ||
      !(Def->isConstexpr() || Def->hasConstantInitialization()))
    return false;
  const APValue *V = Def->getEvaluatedValue();
  return V &&
         constBorrowsAreStatic(*V, Def->getType(), Def->getASTContext(), Seen);
}

static bool
constBorrowsAreStatic(const APValue &V, QualType T, ASTContext &Ctx,
                      llvm::SmallPtrSetImpl<const VarDecl *> &Seen) {
  T = T.getCanonicalType();
  if (!containsBorrow(T))
    return true;
  if (T->isReferenceType() || T->isPointerType()) {
    // const_cast is a constant expression, so the pointee type is checked
    // as well as the object it points at.
    QualType P = T->getPointeeType();
    if (!P.isConstQualified() || P.isVolatileQualified() || !V.isLValue())
      return false;
    if (V.isNullPointer())
      return true;
    // Checked code may read *p, so the whole pointee must lie inside the
    // object: one past the end is a valid constant but not something to read.
    APValue::LValueBase B = V.getLValueBase();
    QualType BT = B.getType();
    if (V.isLValueOnePastTheEnd() || P->isIncompleteType() || BT.isNull() ||
        BT->isIncompleteType() || V.getLValueOffset().isNegative() ||
        V.getLValueOffset() + Ctx.getTypeSizeInChars(P) >
            Ctx.getTypeSizeInChars(BT))
      return false;
    if (const auto *E = B.dyn_cast<const Expr *>())
      return isa<StringLiteral>(E);
    return isStaticConstTableVar(
        dyn_cast_or_null<VarDecl>(B.dyn_cast<const ValueDecl *>()), Seen);
  }
  if (const ArrayType *AT = Ctx.getAsArrayType(T)) {
    if (!V.isArray())
      return false;
    QualType E = AT->getElementType();
    for (unsigned I = 0, N = V.getArrayInitializedElts(); I != N; ++I)
      if (!constBorrowsAreStatic(V.getArrayInitializedElt(I), E, Ctx, Seen))
        return false;
    return !V.hasArrayFiller() ||
           constBorrowsAreStatic(V.getArrayFiller(), E, Ctx, Seen);
  }
  if (const auto *RD = T->getAsCXXRecordDecl()) {
    if (V.isUnion()) {
      const FieldDecl *F = V.getUnionField();
      return !F ||
             constBorrowsAreStatic(V.getUnionValue(), F->getType(), Ctx, Seen);
    }
    if (!V.isStruct() || V.getStructNumBases() != RD->getNumBases())
      return false;
    unsigned I = 0;
    for (const CXXBaseSpecifier &Base : RD->bases())
      if (!constBorrowsAreStatic(V.getStructBase(I++), Base.getType(), Ctx,
                                 Seen))
        return false;
    for (const FieldDecl *F : RD->fields())
      if (!constBorrowsAreStatic(V.getStructField(F->getFieldIndex()),
                                 F->getType(), Ctx, Seen))
        return false;
    return true;
  }
  // Member pointers, and anything else that borrows.
  return false;
}
static bool isStaticConstTableVar(const VarDecl *VD) {
  llvm::SmallPtrSet<const VarDecl *, 8> Seen;
  return isStaticConstTableVar(VD, Seen);
}

// Whether the bytes of T include a pointer anywhere, library internals too.
// A type each of whose bit patterns is a value and that has no padding, so
// std::bit_cast to it always makes a valid object and from it reads no
// indeterminate byte: integers but bool, std::byte, float, double, and
// std::array or C arrays of those. Not bool or an enum (values outside their
// range), long double (padding on x86), pointers or classes.
static bool isEveryBitPatternType(QualType T) {
  T = T.getNonReferenceType().getCanonicalType().getUnqualifiedType();
  if (const auto *AT = dyn_cast<ConstantArrayType>(T.getTypePtr()))
    return isEveryBitPatternType(AT->getElementType());
  if (const auto *BT = T->getAs<BuiltinType>()) {
    if (BT->isBooleanType())
      return false;
    if (BT->isInteger())
      return true;
    return BT->getKind() == BuiltinType::Float ||
           BT->getKind() == BuiltinType::Double;
  }
  if (const auto *ET = T->getAs<EnumType>())
    return isInStd(ET->getDecl()) && ET->getDecl()->getIdentifier() &&
           ET->getDecl()->getName() == "byte";
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  return CTSD && isInStd(CTSD) && CTSD->getIdentifier() &&
         CTSD->getName() == "array" && CTSD->getTemplateArgs().size() == 2 &&
         CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
         isEveryBitPatternType(CTSD->getTemplateArgs()[0].getAsType());
}

static bool containsAnyPointer(QualType T, unsigned Depth = 0) {
  if (Depth > 12)
    return true;
  T = T.getCanonicalType();
  if (T->isReferenceType() || T->isPointerType() || T->isMemberPointerType())
    return true;
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return containsAnyPointer(AT->getElementType(), Depth + 1);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition())
    return false;
  if (RD->isPolymorphic())
    return true;
  for (const FieldDecl *F : RD->fields())
    if (containsAnyPointer(F->getType(), Depth + 1))
      return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (containsAnyPointer(B.getType(), Depth + 1))
      return true;
  return false;
}

// A non-const reference to something holding a borrow (string_view&,
// iterator&): writing through it gives the caller's variable a new borrow
// the caller's checker never sees.
// A forwarding reference parameter (T&& of the function template's own T,
// deduced as an lvalue iterator, as in format_to(OutputIt&& out)) that the
// body never changes gives the callee nothing a by-value copy would not: the
// caller's variable is read, not rebound to a shorter borrow.
static bool isForwardingRefParam(const FunctionDecl *FD, unsigned I);

// stdout and stderr (Darwin: __stdoutp, __stderrp): FILE objects libc owns
// for the whole run and locks on every call.
static bool isStdStream(Sema &S, const Expr *E) {
  const auto *DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts());
  const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  return VD && VD->getIdentifier() && VD->hasExternalStorage() &&
         VD->getDeclContext()->getRedeclContext()->isTranslationUnit() &&
         S.getSourceManager().isInSystemHeader(VD->getLocation()) &&
         VD->getType()->isPointerType() &&
         VD->getType()->getPointeeType()->isRecordType() &&
         llvm::is_contained({StringRef("stdout"), StringRef("stderr"),
                             StringRef("__stdoutp"), StringRef("__stderrp")},
                            VD->getName());
}

// Whether \p Use, a use of a forwarding reference parameter, only reads it:
// copied, read as a value, a const method or operator called on it, or passed
// by value, by const reference, or on to another forwarding reference (which
// is checked where that template is instantiated). Anything else may change it.
static bool onlyReads(Sema &S, const ParentMap &PM, const Expr *Use) {
  const Stmt *Cur = Use;
  const Stmt *Up = PM.getParent(Cur);
  while (Up && (isa<ParenExpr>(Up) ||
                (isa<ImplicitCastExpr>(Up) &&
                 cast<ImplicitCastExpr>(Up)->getCastKind() == CK_NoOp))) {
    Cur = Up;
    Up = PM.getParent(Cur);
  }
  if (!Up)
    return false;
  if (const auto *ICE = dyn_cast<ImplicitCastExpr>(Up))
    return ICE->getCastKind() == CK_LValueToRValue;
  auto ReadsParam = [&](const FunctionDecl *Callee, unsigned I) {
    if (!Callee || I >= Callee->getNumParams())
      return false;
    QualType T = Callee->getParamDecl(I)->getType();
    // A library or __unsafe callee is not checked, and std::move(it) = x
    // writes through its forwarding reference.
    return !T->isReferenceType() ||
           T.getNonReferenceType().isConstQualified() ||
           (isForwardingRefParam(Callee, I) && !isSuppressed(Callee) &&
            !isTrusted(S, Callee->getLocation()));
  };
  auto ArgIndex = [&](ArrayRef<const Expr *> Args) -> std::optional<unsigned> {
    for (unsigned I = 0; I < Args.size(); ++I)
      if (Args[I] == Cur)
        return I;
    return std::nullopt;
  };
  if (const auto *CE = dyn_cast<CXXConstructExpr>(Up)) {
    std::optional<unsigned> I =
        ArgIndex(ArrayRef(CE->getArgs(), CE->getNumArgs()));
    return I && ReadsParam(CE->getConstructor(), *I);
  }
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(Up)) {
    if (MC->getImplicitObjectArgument() == Cur)
      return MC->getMethodDecl() && MC->getMethodDecl()->isConst();
    std::optional<unsigned> I =
        ArgIndex(ArrayRef(MC->getArgs(), MC->getNumArgs()));
    return I && ReadsParam(MC->getDirectCallee(), *I);
  }
  if (const auto *CE = dyn_cast<CallExpr>(Up)) {
    std::optional<unsigned> I =
        ArgIndex(ArrayRef(CE->getArgs(), CE->getNumArgs()));
    if (!I)
      return false;
    const auto *MD = dyn_cast_or_null<CXXMethodDecl>(CE->getDirectCallee());
    if (isa<CXXOperatorCallExpr>(CE) && MD && MD->isInstance())
      return *I == 0 ? MD->isConst() : ReadsParam(MD, *I - 1);
    return ReadsParam(CE->getDirectCallee(), *I);
  }
  return false;
}

static bool isUnchangedForwardingRef(Sema &S, const FunctionDecl *FD,
                                     const ParmVarDecl *P) {
  if (!FD->getBody() || isSuppressed(FD) ||
      !isForwardingRefParam(FD, P->getFunctionScopeIndex()))
    return false;
  ParentMap PM(FD->getBody());
  struct Uses : RecursiveASTVisitor<Uses> {
    const ParmVarDecl *P;
    llvm::SmallVector<const DeclRefExpr *, 4> Found;
    bool VisitDeclRefExpr(DeclRefExpr *E) {
      if (E->getDecl() == P)
        Found.push_back(E);
      return true;
    }
  } V;
  V.P = P;
  V.TraverseStmt(FD->getBody());
  return llvm::all_of(
      V.Found, [&](const DeclRefExpr *E) { return onlyReads(S, PM, E); });
}

// Parameter \p I of \p FD was written T&& for the function template's own T.
static bool isForwardingRefParam(const FunctionDecl *FD, unsigned I) {
  const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
  if (!Pattern)
    Pattern = FD;
  const FunctionTemplateDecl *FTD = Pattern->getDescribedFunctionTemplate();
  if (!FTD)
    return false;
  // Parameters before the first pack match the pattern's one to one.
  for (unsigned J = 0; J <= I; ++J)
    if (J >= Pattern->getNumParams() ||
        Pattern->getParamDecl(J)->isParameterPack())
      return false;
  QualType PT = Pattern->getParamDecl(I)->getType();
  const auto *RR = dyn_cast<RValueReferenceType>(PT.getTypePtr());
  if (!RR || PT.hasQualifiers() || RR->getPointeeType().hasQualifiers())
    return false;
  const auto *TTP = dyn_cast<TemplateTypeParmType>(RR->getPointeeType());
  return TTP && TTP->getDepth() == FTD->getTemplateParameters()->getDepth();
}

static bool isMutableBorrowRef(QualType T) {
  if (!T->isReferenceType())
    return false;
  QualType R = T.getNonReferenceType();
  // An __unsafe class object taken by non-const reference: every call gives
  // it, at worst, every borrow the call could lend (FactsGenerator).
  if (lifetimes::isSafeCXXTrustedClass(R->getAsCXXRecordDecl()))
    return false;
  // A std::pmr container keeps its resource whatever is assigned or added
  // (FactsGenerator), and a swap needs one resource (checkPmrSameResource):
  // through the reference nothing re-points the caller's borrow.
  if (lifetimes::isSafeCXXPmrOnlyBorrow(R))
    return false;
  return !R.isConstQualified() && containsBorrow(R);
}

// A library type Safe C++ refuses, found inside a declared type: either a
// library name (shown as std::Name) or a description of what is wrong.
struct DisallowedStd {
  StringRef Text;
  bool IsName = false;
  StringRef Fix = "it is not on the Safe C++ library list";
  explicit operator bool() const { return !Text.empty(); }
};

static DisallowedStd disallowedStdType(QualType T);

// The fix disallowedStdType gives a std::pmr container of views.
static constexpr StringRef PmrOfBorrowsFix = "pmr-of-borrows";

static bool isTrustedClass(const CXXRecordDecl *RD) {
  return lifetimes::isSafeCXXTrustedClass(RD);
}

// The field that makes an unmarked class a view class: a reference, or a
// view (string_view, span, an iterator, another view class). A raw pointer
// alone does not: it stays refused as a field.
static const FieldDecl *viewClassField(const CXXRecordDecl *RD) {
  for (const FieldDecl *F : RD->fields()) {
    QualType T = F->getType();
    if (T->isReferenceType() ||
        (!T->isPointerType() && lifetimes::isPointerLikeType(T) &&
         containsBorrow(T)))
      return F;
  }
  return nullptr;
}

// Says why a class without [[gsl::Pointer]] is held to the view class rules.
// [[clang::lifetime_params]] also adds an implicit mark; that class says so
// itself.
static void noteInferredViewClass(Sema &S, const CXXRecordDecl *RD) {
  if (const auto *A = RD ? RD->getAttr<PointerAttr>() : nullptr;
      A && A->isImplicit() && lifetimes::isSafeCXXViewClass(RD) &&
      !lifetimes::getLifetimeParams(RD))
    if (const FieldDecl *F = viewClassField(RD))
      S.Diag(F->getLocation(), diag::note_safe_cxx_inferred_view_class)
          << RD << F;
}

// Whether a value of T holds an __unsafe class object: itself, an array of
// one, or a std class with one among its type arguments (in_fun_result,
// pair, optional, vector).
static bool holdsTrustedObject(QualType T, unsigned Depth = 0) {
  T = T.getNonReferenceType();
  while (const ArrayType *AT = T->getAsArrayTypeUnsafe())
    T = AT->getElementType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // Too deep to follow: assume it does.
  if (Depth > 64)
    return true;
  if (isTrustedClass(RD))
    return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CTSD && isInStd(CTSD))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          holdsTrustedObject(A.getAsType(), Depth + 1))
        return true;
  return false;
}

// Whether an __unsafe class may store a borrow, a writable one: its __unsafe
// members can keep one anywhere (a field, a base, a std type with a no-op
// deleter, a static table keyed by this), which no look at its declaration
// can rule out. Only [[gsl::Owner]], a promise in its audited contract that it
// owns what it points to, says it stores none.
static bool trustedClassStoresBorrow(const CXXRecordDecl *RD) {
  return !RD->hasAttr<OwnerAttr>();
}

// Whether T holds an __unsafe class object that may store a borrow and whose
// destructor runs code, which the drop check (T14) orders against what it
// borrows. std and [[gsl::Owner]] templates hold what their arguments name.
static bool holdsDestructingTrusted(QualType T, unsigned Depth = 0) {
  T = T.getNonReferenceType();
  while (const ArrayType *AT = T->getAsArrayTypeUnsafe())
    T = AT->getElementType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  // Too deep to follow: assume it does.
  if (Depth > 64)
    return true;
  if (isTrustedClass(RD))
    return T.isDestructedType() == QualType::DK_cxx_destructor &&
           trustedClassStoresBorrow(RD);
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CTSD && (isInStd(CTSD) || RD->hasAttr<OwnerAttr>()))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          holdsDestructingTrusted(A.getAsType(), Depth + 1))
        return true;
  return false;
}

// Whether T holds several such objects, ones storing a mutable borrow, in one
// container (a C array, or a std container other than optional and the smart
// pointers). The drop check orders whole variables; inside a container,
// destruction, clear() and pop_* run one element's destructor while another
// may still borrow what it frees.
static bool holdsSeveralDestructingTrusted(QualType T, unsigned Depth = 0) {
  T = T.getNonReferenceType();
  if (T->isArrayType())
    return holdsDestructingTrusted(T);
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T->getAsCXXRecordDecl());
  if (!CTSD || !(isInStd(CTSD) || CTSD->hasAttr<OwnerAttr>()))
    return false;
  // Too deep to follow: assume it does.
  if (Depth > 64)
    return true;
  StringRef N = CTSD->getName();
  bool Single = N == "optional" || N == "unique_ptr" || N == "shared_ptr" ||
                N == "weak_ptr" || N == "variant" || N == "reference_wrapper";
  // A deleter, allocator, comparator or hash names the element type but holds
  // no element (unique_ptr<T, default_delete<T>>, vector<T, allocator<T>>).
  auto Policy = [](QualType T) {
    const auto *RD = T->getAsCXXRecordDecl();
    return RD && isInStd(RD) && RD->getIdentifier() &&
           llvm::is_contained({"default_delete", "allocator", "less", "greater",
                               "hash", "equal_to", "char_traits"},
                              RD->getName());
  };
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
    if (A.getKind() == TemplateArgument::Type && !Policy(A.getAsType()) &&
        (Single ? holdsSeveralDestructingTrusted(A.getAsType(), Depth + 1)
                : holdsDestructingTrusted(A.getAsType())))
      return true;
  return false;
}

// A std::unique_ptr or std::vector of __unsafe class objects, held as a field
// of an __unsafe class. containsBorrow counts the objects as views (checked
// code takes them as borrowing everything they were built from), but the
// field owns them: the checker follows it as it follows a local of that type,
// and its checked members name it the way outside code names such a local.
// What the objects borrow came from the class's own members, so the class
// borrows it too. A vector of objects whose destructors may read a borrow
// stays raw (T14: one element's destructor may run while another borrows what
// it frees), as does anything holding a raw borrow besides the objects.
static bool isTrustedOwnerField(QualType T) {
  return lifetimes::isSafeCXXTrustedOwnerType(T) &&
         !holdsSeveralDestructingTrusted(T);
}

// A field of an __unsafe class that only its __unsafe members may name: one
// a checked class could not have (a raw pointer, reference, view or iterator,
// a mutable field, a union member, a library type not on the Safe C++ list),
// or one marked __unsafe (say, a buffer left uninitialized for speed). Its
// other fields hold values the checker follows, and its checked members use
// them freely.
static bool isTrustedOwnerField(QualType T);
static bool isRawTrustedField(const FieldDecl *F) {
  const auto *RD = dyn_cast<CXXRecordDecl>(F->getParent());
  return isTrustedClass(RD) &&
         (RD->isUnion() || F->isMutable() ||
          (containsBorrow(F->getType()) && !isTrustedOwnerField(F->getType())) ||
          disallowedStdType(F->getType()) ||
          llvm::any_of(F->attrs(),
                       [](const Attr *A) { return isSuppressed(A); }));
}

// A static member of an __unsafe class that only its __unsafe members may
// name: one that is not a constant of plain value type.
static bool isRawTrustedStatic(const VarDecl *VD) {
  const auto *RD = dyn_cast<CXXRecordDecl>(VD->getDeclContext());
  return VD->isStaticDataMember() && isTrustedClass(RD) &&
         (!VD->getType().isConstQualified() || containsBorrow(VD->getType()));
}

// Whether destroying a T runs user code (a destructor of a class that is
// not the standard library's), which at exit may read statics already
// destroyed.
// What a static may hold: a trivially destructible value, or a string or
// library container of those, or a class with a compiler-written destructor
// made of those. Anything else (a smart pointer, tuple, variant, deleter, a
// class with a destructor of its own) can run user code when statics are
// destroyed, through dispatch the checker cannot follow.
static bool isPlainStaticType(QualType T, unsigned Depth = 0) {
  if (Depth > 8)
    return false;
  T = T.getCanonicalType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return isPlainStaticType(AT->getElementType(), Depth + 1);
  if (!T.isDestructedType())
    return true;
  static const llvm::StringSet<> Containers = {
      "basic_string",  "vector",    "array",       "map",
      "set",           "multimap",  "multiset",    "unordered_map",
      "unordered_set", "deque",     "list",        "optional",
      "pair",          "allocator", "char_traits", "less",
      "greater",       "hash",      "equal_to"};
  StringRef N = stdRecordName(T);
  // A class of our own whose destructor the compiler writes and that has no
  // virtual dispatch only destroys its bases and fields, so it runs user code
  // exactly when one of those does (#145).
  if (N.empty()) {
    const auto *RD = T->getAsCXXRecordDecl();
    if (!RD || !RD->hasDefinition() || isInStd(RD) || RD->isPolymorphic() ||
        RD->isUnion() || RD->hasUserDeclaredDestructor())
      return false;
    for (const CXXBaseSpecifier &B : RD->bases())
      if (B.isVirtual() || !isPlainStaticType(B.getType(), Depth + 1))
        return false;
    for (const FieldDecl *F : RD->fields())
      if (!isPlainStaticType(F->getType(), Depth + 1))
        return false;
    return true;
  }
  if (!Containers.contains(N))
    return false;
  if (const auto *CTSD =
          dyn_cast<ClassTemplateSpecializationDecl>(T->getAsCXXRecordDecl()))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          !isPlainStaticType(A.getAsType(), Depth + 1))
        return false;
  return true;
}

static bool runsUserDestructor(QualType T, unsigned Depth = 0) {
  if (Depth > 8)
    return true;
  T = T.getCanonicalType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return runsUserDestructor(AT->getElementType(), Depth + 1);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition())
    return false;
  if (!stdRecordName(RD).empty() || isInStd(RD)) {
    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
      for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
        if (A.getKind() == TemplateArgument::Type &&
            runsUserDestructor(A.getAsType(), Depth + 1))
          return true;
    return false;
  }
  // An empty body ({}) runs no code of its own.
  if (const CXXDestructorDecl *D = RD->getDestructor();
      D && D->isUserProvided()) {
    const auto *Body = dyn_cast_or_null<CompoundStmt>(D->getBody());
    if (!Body || !Body->body_empty())
      return true;
  }
  for (const FieldDecl *F : RD->fields())
    if (runsUserDestructor(F->getType(), Depth + 1))
      return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (runsUserDestructor(B.getType(), Depth + 1))
      return true;
  return false;
}

// X itself (not X's variable) for X.begin() / std::begin(X), as rangeEndOf
// reads it.
static const Expr *rangeBaseOf(const Expr *E) {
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

// For X.begin() / X.end() / std::begin(X) (and c-, r-, cr- forms): the
// variable X and the method's name.
static const ValueDecl *rangeEndOf(const Expr *E, StringRef &Name) {
  E = E->IgnoreImplicit();
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
      CE && CE->getNumArgs() == 1)
    E = CE->getArg(0)->IgnoreImplicit();
  const Expr *Base = nullptr;
  const FunctionDecl *Callee = nullptr;
  if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E)) {
    Base = MC->getImplicitObjectArgument();
    Callee = MC->getMethodDecl();
  } else if (const auto *C = dyn_cast<CallExpr>(E); C && C->getNumArgs() == 1) {
    Base = C->getArg(0);
    Callee = C->getDirectCallee();
    // std::begin(v), not a begin() of our own that may return anything.
    if (Callee && !isInStd(Callee))
      return nullptr;
  }
  if (!Base || !Callee || !Callee->getIdentifier())
    return nullptr;
  Name = Callee->getName();
  if (auto OC = lifetimes::getSafeCXXCall(Base->IgnoreParenImpCasts());
      OC && OC->getNumArgs() == 1 &&
      (OC->getOperator() == OO_Arrow || OC->getOperator() == OO_Star))
    Base = OC->getArg(0);
  // Only a library container or view is trusted to hand out a begin() and
  // end() of one range; a class of our own could return two members'.
  if (const auto *DRE = dyn_cast<DeclRefExpr>(Base->IgnoreParenImpCasts()))
    if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl());
        VD && !stdRecordName(VD->getType()).empty())
      return VD;
  // A container member of this object: names.begin(), names.end().
  if (const auto *ME = dyn_cast<MemberExpr>(Base->IgnoreParenImpCasts()))
    if (const auto *FD = dyn_cast<FieldDecl>(ME->getMemberDecl());
        FD && isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()) &&
        !stdRecordName(FD->getType()).empty())
      return FD;
  return nullptr;
}

// Library iterators that do not check their bounds (tree, hash, list and
// deque iterators): dereferencing end() or stepping past begin() is not
// caught at run time.
// An iterator that grows its container or writes to a stream: it cannot run
// past an end.
// A parameter through which the callee may change what the caller passed:
// T&, auto& and auto&& (a forwarding reference binds an lvalue as T&).
// A parameter through which a callee can change its argument: a writable
// reference, or a view taken by value that can write (std::span<T>, a view
// class with a writable borrow), since a copy of a view writes what it views.
// A const reference to a writable view still writes through the view
// (const std::span<T>& writes T). A deduced parameter (auto, const auto&,
// auto...) is judged by Elem, the element type the library passes it, when
// known; otherwise only a writable auto& counts.
static bool isWritableParamType(QualType T, QualType Elem = QualType()) {
  // auto&... xs: judge the pattern each element of the pack gets.
  if (const auto *PE = T->getAs<PackExpansionType>())
    T = PE->getPattern();
  if (T->isReferenceType()) {
    if (!T.getNonReferenceType().isConstQualified())
      return true;
    T = T.getNonReferenceType().getUnqualifiedType();
  }
  if (T->isDependentType()) {
    if (Elem.isNull())
      return false;
    T = Elem.getNonReferenceType().getUnqualifiedType();
  }
  // std::nullptr_t points at nothing, so nothing can be written through it.
  if (T->isNullPtrType())
    return false;
  return lifetimes::isPointerLikeType(T) && !viewPointsAtConst(T);
}
// FD's declaration with every writable parameter made read-only, as a fix
// note prints it: bool cmp(std::span<const int> a, std::span<const int> b).
// Empty when a parameter has no read-only spelling we can build (an iterator,
// a view class of our own).
static std::string readOnlySignature(Sema &S, const FunctionDecl *FD) {
  PrintingPolicy P = S.getPrintingPolicy();
  auto Print = [&](QualType T) { return T.getAsString(P); };
  std::string Out =
      Print(FD->getReturnType()) + " " + FD->getNameAsString() + "(";
  for (const ParmVarDecl *Param : FD->parameters()) {
    QualType T = Param->getType();
    std::string Spelled;
    if (!isWritableParamType(T)) {
      // Writable deeper inside (std::optional<std::span<T>>): no one-word fix.
      if (lifetimes::safeCXXTypeCanWrite(T, QualType()))
        return "";
      Spelled = Print(T);
    } else if (T->isReferenceType()) {
      Spelled = Print(T.getNonReferenceType().withConst()) + " &";
      if (T.getNonReferenceType()->isPointerType() ||
          lifetimes::isPointerLikeType(T.getNonReferenceType()))
        return ""; // a writable view held by reference: no one-word fix
    } else if (T->isPointerType()) {
      Spelled = Print(S.Context.getPointerType(
          T->getPointeeType().withConst()));
    } else if (const auto *CT = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
                   T->getAsCXXRecordDecl());
               CT && stdRecordName(CT) == "span" &&
               CT->getTemplateArgs().size() >= 1 &&
               CT->getTemplateArgs()[0].getKind() == TemplateArgument::Type) {
      Spelled = "std::span<" +
                Print(CT->getTemplateArgs()[0].getAsType().withConst()) + ">";
    } else {
      return "";
    }
    if (Param != FD->parameters().front())
      Out += ", ";
    Out += Spelled;
    if (!Param->getName().empty())
      Out += (Spelled.back() == '&' ? "" : " ") + Param->getNameAsString();
  }
  return Out + ")";
}

// SCX0001's fix when the callee only reads through the overlapping
// parameters: make them const, as its declaration would read. Only for a
// free function whose body is visible and never writes through them, and
// only when every writable parameter of the two can be made const (a
// writable one left over still overlaps the other). Views are left out:
// a write through a span is a const call on the span, which the mutation
// analysis does not see.
std::string clang::SafeCXXConstParamsFix(Sema &S, const Expr *Call,
                                         ArrayRef<const Expr *> Overlapping,
                                         std::string &Sig,
                                         SourceLocation &DeclLoc) {
  const auto *CE = dyn_cast_or_null<CallExpr>(Call);
  if (!CE || isa<CXXOperatorCallExpr, CXXMemberCallExpr>(CE))
    return "";
  const FunctionDecl *FD = CE->getDirectCallee();
  const FunctionDecl *Def = nullptr;
  if (!FD || isa<CXXMethodDecl>(FD) || isInStd(FD) || FD->isVariadic() ||
      !FD->hasBody(Def) || !Def || !Def->getBody() ||
      SafeCXXIsUnsafeFunction(Def))
    return "";
  llvm::SmallSetVector<unsigned, 2> Targets;
  for (const Expr *E : Overlapping) {
    std::optional<unsigned> Index;
    for (unsigned I = 0; I < CE->getNumArgs() && I < Def->getNumParams(); ++I)
      if (CE->getArg(I) == E ||
          CE->getArg(I)->IgnoreImplicit() == E->IgnoreImplicit())
        Index = I;
    if (!Index)
      return "";
    QualType T = Def->getParamDecl(*Index)->getType();
    if (!isWritableParamType(T))
      continue;
    QualType Pointee = T->isReferenceType() || T->isPointerType()
                           ? T->getPointeeType()
                           : QualType();
    if (Pointee.isNull() || lifetimes::isPointerLikeType(Pointee) ||
        Pointee->isPointerType() || Pointee->isDependentType())
      return "";
    Targets.insert(*Index);
  }
  if (Targets.empty())
    return "";
  // Name the parameters in declaration order, not argument-pair order.
  SmallVector<unsigned, 2> Order(Targets.begin(), Targets.end());
  llvm::sort(Order);
  // This runs during Sema, before the translation unit is complete. The
  // analyzer's matchers use the AST parent map, which is built once and
  // cached: a function parsed after the first build is missing from it, and
  // matching inside it asserts. Scope the traversal to this definition, so
  // the parent map is built for it alone, and restore the scope afterwards.
  std::vector<Decl *> OldScope = S.Context.getTraversalScope();
  S.Context.setTraversalScope({const_cast<FunctionDecl *>(Def)});
  bool Mutated = false;
  {
    ExprMutationAnalyzer Mut(*Def->getBody(), S.Context);
    for (unsigned I : Targets) {
      const ParmVarDecl *P = Def->getParamDecl(I);
      if (P->getName().empty() || (P->getType()->isReferenceType()
                                       ? Mut.isMutated(P)
                                       : Mut.isPointeeMutated(P))) {
        Mutated = true;
        break;
      }
    }
  }
  S.Context.setTraversalScope(OldScope);
  if (Mutated)
    return "";
  PrintingPolicy PP = S.getPrintingPolicy();
  std::string Names;
  Sig = FD->getReturnType().getAsString(PP) + " " + FD->getNameAsString() + "(";
  for (unsigned I = 0; I < Def->getNumParams(); ++I) {
    const ParmVarDecl *P = Def->getParamDecl(I);
    QualType T = P->getType();
    std::string Spelled =
        !Targets.contains(I)       ? T.getAsString(PP)
        : T->isReferenceType()     ? T.getNonReferenceType().withConst()
                                         .getAsString(PP) + " &"
                                   : S.Context.getPointerType(
                                         T->getPointeeType().withConst())
                                         .getAsString(PP);
    if (I)
      Sig += ", ";
    Sig += Spelled;
    if (!P->getName().empty())
      Sig += (Spelled.back() == '&' || Spelled.back() == '*' ? "" : " ") +
             P->getNameAsString();
  }
  Sig += ")";
  for (unsigned K = 0; K < Order.size(); ++K)
    Names += (K ? " and '" : "'") +
             Def->getParamDecl(Order[K])->getNameAsString() + "'";
  DeclLoc = Def->getLocation();
  return Names;
}

// The function an argument names: f or &f.
static const FunctionDecl *calledFunction(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  if (const auto *UO = dyn_cast<UnaryOperator>(E);
      UO && UO->getOpcode() == UO_AddrOf)
    E = UO->getSubExpr()->IgnoreParenImpCasts();
  const auto *DRE = dyn_cast<DeclRefExpr>(E);
  return DRE ? dyn_cast<FunctionDecl>(DRE->getDecl()) : nullptr;
}

// A raw pointer field kept as a borrow is a reference field of a class with a
// lifetime parameter: its type, when that fits (every other field is a borrow
// or a plain value, or the class would be a view class holding an owner).
static std::string borrowAsReference(Sema &S, const CXXRecordDecl *RD,
                                     const FieldDecl *F) {
  QualType T = F->getType();
  if (!T->isPointerType() || T->isFunctionPointerType() ||
      T->getPointeeType()->isVoidType())
    return "";
  for (const FieldDecl *G : RD->fields())
    if (G != F && !G->getType()->isScalarType() &&
        !G->getType()->isReferenceType() &&
        !lifetimes::isPointerLikeType(G->getType()))
      return "";
  return T->getPointeeType().getAsString(S.getPrintingPolicy()) + " &";
}

// A field's declaration with a default value, as a fix note prints it.
static std::string fieldWithDefault(Sema &S, const FieldDecl *F) {
  if (F->getType()->isArrayType())
    return "add {} after '" + F->getNameAsString() + "' in its declaration";
  return F->getType().getAsString(S.getPrintingPolicy()) + " " +
         F->getNameAsString() + "{};";
}

// Callee, handed to library function Lib, takes two or more writable
// references or views: the library may pass one element as both. The fix
// note goes at Callee's declaration, with its read-only signature when we
// can spell it.
static void refuseWritableCallback(Sema &S, const Expr *Arg,
                                   const FunctionDecl *Lib,
                                   const FunctionDecl *Callee) {
  std::string LibName = calledName(Lib).str();
  if (isInStd(Lib))
    LibName = "std::" + LibName;
  bool Lambda = Callee && isa<CXXMethodDecl>(Callee) &&
                cast<CXXMethodDecl>(Callee)->getParent()->isLambda();
  std::string Bare = !Callee || Lambda ? "the lambda" : nameOf(Callee);
  if (Callee && !Lambda && isa<CXXMethodDecl>(Callee))
    Bare = nameOf(cast<CXXMethodDecl>(Callee)->getParent());
  std::string Quoted = !Callee || Lambda ? quoted(S, Arg, "the callable")
                                         : "'" + Bare + "'";
  if (!Callee)
    Bare = "the callable";
  bool Refs = Callee && llvm::any_of(Callee->parameters(),
                                     [](const ParmVarDecl *P) {
                                       return P->getType()->isReferenceType() &&
                                              isWritableParamType(P->getType());
                                     });
  std::string Sig =
      Callee && !Lambda && !isa<CXXMethodDecl>(Callee)
          ? readOnlySignature(S, Callee)
          : "";
  SourceLocation At = Callee ? Callee->getLocation() : SourceLocation();
  refuse(S, Arg->getBeginLoc(), Rule::WritableCallback,
         {LibName, Quoted, Refs ? "references" : "views", Sig, Bare},
         {At, At});
}
static bool isWritableRefParam(const ParmVarDecl *P) {
  return isWritableParamType(P->getType());
}
// The element type a library function hands its callable: the value_type of
// the first iterator or range argument.
static QualType libraryElementType(ArrayRef<const Expr *> Args) {
  for (const Expr *A : Args) {
    const auto *RD = A->getType().getNonReferenceType()->getAsCXXRecordDecl();
    if (!RD || !RD->hasDefinition())
      continue;
    for (const NamedDecl *ND :
         RD->lookup(&RD->getASTContext().Idents.get("value_type")))
      if (const auto *TD = dyn_cast<TypedefNameDecl>(ND))
        return TD->getUnderlyingType().getCanonicalType();
  }
  return QualType();
}


// Core rule 6, the unchecked boundary. std calls what it is given with no
// checked call site, so it may hand one object to two parameters (equal over
// one range, a heap comparing an element with itself). A body takes its
// parameters to be apart (core rule 4), so a callable that may be called with
// two arguments, one of them able to write, may never reach std. Both halves
// are defined from the language, not from a list of shapes:
//  - "may be called" is [over.call.object]: every operator(), own or
//    inherited, plain or template, and every conversion to a pointer or
//    reference to function, own or inherited.
//  - "able to write" is a non-const borrow reachable anywhere inside the
//    parameter's type (deepWritable). A type it cannot see into counts.
namespace rule6 {
using Target = lifetimes::SafeCXXCallTarget;
static bool deepWritable(QualType T, QualType Elem,
                         llvm::SmallPtrSetImpl<const Type *> &) {
  return lifetimes::safeCXXTypeCanWrite(T, Elem);
}
static bool deepBorrows(QualType T, QualType Elem,
                        llvm::SmallPtrSetImpl<const Type *> &) {
  return lifetimes::safeCXXTypeReachesMemory(T, Elem);
}
static void addFunctionType(QualType FT, llvm::SmallVectorImpl<Target> &Out) {
  lifetimes::safeCXXFunctionTypeTargets(FT, Out);
}
static void callTargets(const CXXRecordDecl *RD,
                        llvm::SmallVectorImpl<Target> &Out,
                        llvm::SmallPtrSetImpl<const CXXRecordDecl *> &) {
  lifetimes::safeCXXCallTargets(RD, Out);
}

static bool targetAliasUnsafe(const Target &Tg, QualType Elem) {
  llvm::SmallPtrSet<const Type *, 8> Seen;
  unsigned Reaching = Tg.Variadic ? 2 : 0;
  bool Writes = Tg.Variadic && Tg.Params.empty();
  for (QualType P : Tg.Params) {
    if (!deepBorrows(P, Elem, Seen))
      continue;
    Reaching += !P.isNull() && P->getAs<PackExpansionType>() ? 2 : 1;
    Writes |= deepWritable(P, Elem, Seen);
  }
  return Reaching >= 2 && Writes;
}

// True when T, given to std as a template argument, could be called by std
// with one object as two arguments one of which writes.
static bool aliasUnsafe(QualType T, QualType Elem, unsigned Depth = 0) {
  if (T.isNull())
    return false;
  // Template arguments nest finitely; this only stops a runaway, and
  // counts what it stops at as a callable that may alias.
  if (Depth > 64)
    return true;
  T = T.getNonReferenceType().getCanonicalType().getUnqualifiedType();
  llvm::SmallVector<Target, 4> Targets;
  if (T->isFunctionPointerType() || T->isFunctionType()) {
    addFunctionType(T, Targets);
  } else if (const auto *RD = T->getAsCXXRecordDecl()) {
    // A std wrapper (std::function<bool(A&, B&)>, reference_wrapper<F>)
    // calls what its type arguments name.
    if (const auto *CT = dyn_cast<ClassTemplateSpecializationDecl>(RD);
        CT && isInStd(CT)) {
      for (const TemplateArgument &A : CT->getTemplateArgs().asArray())
        if (A.getKind() == TemplateArgument::Type) {
          QualType AT = A.getAsType();
          const auto *ARD = AT->getAsCXXRecordDecl();
          // Any class is looked into: a std wrapper's own arguments
          // (reference_wrapper<function<...>>) are judged in turn.
          bool Callable = AT->isFunctionType() || AT->isFunctionPointerType() ||
                          ARD;
          if (Callable && aliasUnsafe(AT, Elem, Depth + 1))
            return true;
        }
      return false;
    }
    // std's own function objects (std::ranges::less, std::plus) are std
    // code, covered by std's contract like its algorithms.
    if (isInStd(RD))
      return false;
    llvm::SmallPtrSet<const CXXRecordDecl *, 4> Seen;
    callTargets(RD, Targets, Seen);
  }
  // Overlap needs two parameters that reach memory (a pack or a C variadic
  // may be any number of them), one of them able to write.
  for (const Target &Tg : Targets)
    if (targetAliasUnsafe(Tg, Elem))
      return true;
  return false;
}
} // namespace rule6

// The call operators a callable object offers: a lambda's, generic or not,
// and a class's own operator() overloads and templates (their patterns, so
// instantiations the library makes later are judged too).
static void callOperators(const CXXRecordDecl *RD,
                          llvm::SmallVectorImpl<const FunctionDecl *> &Out) {
  RD = RD->getDefinition();
  if (!RD)
    return;
  for (const Decl *D : RD->decls()) {
    if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D))
      D = FTD->getTemplatedDecl();
    if (const auto *MD = dyn_cast<CXXMethodDecl>(D);
        MD && MD->getOverloadedOperator() == OO_Call)
      Out.push_back(MD);
  }
}

// std::priority_queue<T, V, Cmp>, std::set<T, Cmp>: a comparator given as a
// template argument is called by the library like one passed to sort.
static bool hasAliasUnsafeCallableArg(QualType T) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T.getNonReferenceType()->getAsCXXRecordDecl());
  if (!CTSD || !isInStd(CTSD))
    return false;
  QualType Elem;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
    if (A.getKind() == TemplateArgument::Type) {
      if (Elem.isNull())
        Elem = A.getAsType();
      else if (rule6::aliasUnsafe(A.getAsType(), Elem))
        return true;
    }
  return false;
}

static bool allTypeArgs(ArrayRef<TemplateArgument> Args,
                        llvm::function_ref<bool(QualType)> F);

// A library class that stores a callable whose type it erases and runs it
// from a const operator(): std::function, and any other such holder (its
// type argument is a call signature R(Args...)). The const is a promise the
// stored callable has to keep, since a caller holding a borrow into what
// the holder reaches sees only a const call.
static bool runsTargetThroughConst(const CXXRecordDecl *RD) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(RD);
  // A library internal (libc++'s __value_func) is reached only through the
  // public holder, which is checked.
  if (!CTSD || !isInStd(CTSD) || !CTSD->hasDefinition() ||
      !CTSD->getIdentifier() || isReservedName(CTSD->getName()))
    return false;
  if (!llvm::any_of(CTSD->getTemplateArgs().asArray(),
                    [](const TemplateArgument &A) {
                      return A.getKind() == TemplateArgument::Type &&
                             A.getAsType()->isFunctionProtoType();
                    }))
    return false;
  llvm::SmallVector<const FunctionDecl *, 2> Ops;
  callOperators(CTSD, Ops);
  return llvm::any_of(Ops, [](const FunctionDecl *Op) {
    return cast<CXXMethodDecl>(Op)->isConst();
  });
}

// Whether something reached through a const T can still be written: a
// mutable field, a non-const pointer or reference, a view of non-const
// elements, an __unsafe class (its methods are not checked). Owning library
// types hold what their type arguments say they hold.
static bool writableThroughConst(QualType T,
                                 llvm::SmallPtrSetImpl<const Type *> &Seen) {
  T = T.getCanonicalType();
  if (T->isReferenceType() || T->isPointerType())
    return !T->getPointeeType().isConstQualified() &&
           !T->getPointeeType()->isFunctionType();
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return writableThroughConst(AT->getElementType(), Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !Seen.insert(T.getTypePtr()).second)
    return false;
  if (isTrustedClass(RD))
    return true;
  if (isInStd(RD)) {
    // A held std::function was itself checked when its target went in.
    if (runsTargetThroughConst(RD))
      return false;
    // A pointer-like class hands out its object through const methods (a
    // const shared_ptr<T> or unique_ptr<T> gives T&, a span<T> gives T&;
    // weak_ptr<T>::lock() gives a shared_ptr<T>). A write to a number or
    // enum there moves or frees nothing, so only a class object counts.
    if (RD->hasDefinition())
      for (const CXXMethodDecl *MD : RD->getDefinition()->methods()) {
        if (!MD->isConst() || MD->getAccess() != AS_public ||
            (MD->getIdentifier() && isReservedName(MD->getName())))
          continue;
        QualType R = MD->getReturnType();
        if ((R->isReferenceType() || R->isPointerType()) &&
            !R->getPointeeType().isConstQualified() &&
            R->getPointeeType()->isRecordType())
          return true;
        if (R->isRecordType() &&
            R->getAsCXXRecordDecl()->getCanonicalDecl() !=
                RD->getCanonicalDecl() &&
            writableThroughConst(R, Seen))
          return true;
      }
    const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
    return CTSD &&
           !allTypeArgs(CTSD->getTemplateArgs().asArray(), [&](QualType A) {
             return !writableThroughConst(A, Seen);
           });
  }
  RD = RD->getDefinition();
  if (!RD)
    return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (writableThroughConst(B.getType(), Seen))
      return true;
  for (const FieldDecl *F : RD->fields())
    if (F->isMutable() || writableThroughConst(F->getType(), Seen))
      return true;
  return false;
}

// A callable that may go into such a holder: like Rust's Fn, a const call of
// it changes nothing it holds. Each call operator is const and nothing it
// holds is writable through const. A mutable lambda or a functor with a
// non-const operator() would let the holder's const call change the
// callable's own state while a borrow into that state is live in an outer
// call of the same callable (it reaches itself again through a const
// reference to the holder).
static bool canWriteThroughConstCall(QualType T) {
  T = T.getNonReferenceType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false; // a function or function pointer holds nothing
  if (runsTargetThroughConst(RD))
    return false;
  llvm::SmallVector<const FunctionDecl *, 2> Ops;
  callOperators(RD, Ops);
  if (llvm::any_of(Ops, [](const FunctionDecl *Op) {
        return !cast<CXXMethodDecl>(Op)->isConst();
      }))
    return true;
  llvm::SmallPtrSet<const Type *, 8> Seen;
  return writableThroughConst(T, Seen);
}

// Threads. A thread takes only what it owns (Send); what several threads
// reach is read-only, atomic, or a monitor (Sync), as in Rust.

// A monitor: a class of our own with a std::mutex field. Its fields are
// private and every method locks the mutex first, so it can be shared.
static bool isMonitorClass(const CXXRecordDecl *RD) {
  RD = RD ? RD->getDefinition() : nullptr;
  // An __unsafe class's methods may reach state the lock does not guard.
  if (!RD || isInStd(RD) || RD->isLambda() ||
      lifetimes::isSafeCXXTrustedClass(RD))
    return false;
  // The monitor rules are checked only on checked code: a class in a system
  // header with a mutex field (safe::guarded) states what threads may do
  // with it in API notes, like any library class.
  if (RD->getASTContext().getSourceManager().isInSystemHeader(
          RD->getLocation()))
    return false;
  return llvm::any_of(RD->fields(), [](const FieldDecl *F) {
    return stdRecordName(F->getType()) == "mutex";
  });
}

// What threads may do with a library class whose fields do not say it (a
// std::function erases what it holds; a shared_ptr shares its object). It
// comes from safecxx-std.apinotes (or another library's API notes), which
// attach the attribute implicitly; one written in source is ignored until a
// trusted class may state it. A specialization takes it from its template.
static std::optional<SafeCXXThreadAttr::ThreadKind>
libraryThreadKind(const CXXRecordDecl *RD) {
  auto From = [](const Decl *D) -> std::optional<SafeCXXThreadAttr::ThreadKind> {
    if (const auto *A = D ? D->getAttr<SafeCXXThreadAttr>() : nullptr;
        A && A->isImplicit())
      return A->getKind();
    return std::nullopt;
  };
  if (!RD)
    return std::nullopt;
  if (auto K = From(RD))
    return K;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    for (const CXXRecordDecl *P =
             CTSD->getSpecializedTemplate()->getTemplatedDecl();
         P; P = P->getPreviousDecl())
      if (auto K = From(P))
        return K;
  for (const CXXRecordDecl *P = RD->getPreviousDecl(); P;
       P = P->getPreviousDecl())
    if (auto K = From(P))
      return K;
  return std::nullopt;
}

using SendSeen = llvm::SmallPtrSetImpl<const void *>;

// A jthread anywhere inside: a field, a base, an element, a type argument.
static bool containsJThread(QualType T, SendSeen &Seen) {
  T = T.getNonReferenceType().getCanonicalType();
  if (const auto *AT = dyn_cast<ConstantArrayType>(T.getTypePtr()))
    return containsJThread(AT->getElementType(), Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !Seen.insert(T.getTypePtr()).second)
    return false;
  if (stdRecordName(T) == "jthread")
    return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      ArrayRef<TemplateArgument> As = A;
      if (A.getKind() == TemplateArgument::Pack)
        As = A.pack_elements();
      for (const TemplateArgument &E : As)
        if (E.getKind() == TemplateArgument::Type &&
            containsJThread(E.getAsType(), Seen))
          return true;
    }
  if (isInStd(RD) || !(RD = RD->getDefinition()))
    return false;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (containsJThread(B.getType(), Seen))
      return true;
  for (const FieldDecl *F : RD->fields())
    if (containsJThread(F->getType(), Seen))
      return true;
  return false;
}

static bool isSendType(QualType T, SendSeen &Seen, bool UnderConst);
static bool allTypeArgs(ArrayRef<TemplateArgument> Args,
                        llvm::function_ref<bool(QualType)> F);

// A library class marked sync (std::atomic): several threads may use one at
// once, and each value it takes or hands back moves between threads, so every
// type argument must be Send (atomic<int>, not atomic<int *>).
static bool isLibrarySyncType(QualType T, SendSeen &Seen) {
  const auto *RD = T->getAsCXXRecordDecl();
  if (libraryThreadKind(RD) != SafeCXXThreadAttr::Sync)
    return false;
  const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
  return !CTSD ||
         allTypeArgs(CTSD->getTemplateArgs().asArray(), [&](QualType A) {
           return isSendType(A, Seen, /*UnderConst=*/false);
         });
}

static bool isLibrarySyncType(QualType T) {
  llvm::SmallPtrSet<const void *, 8> Seen;
  return isLibrarySyncType(T, Seen);
}

// Several threads may reach it at once.
static bool isSyncType(QualType T, SendSeen &Seen) {
  if (isLibrarySyncType(T, Seen) || isMonitorClass(T->getAsCXXRecordDecl()))
    return true;
  // Read-only all the way down: what it reaches must also be Sync.
  return T.isConstQualified() &&
         isSendType(T.getUnqualifiedType(), Seen, /*UnderConst=*/true);
}

// Type arguments of a library template, packs (tuple, variant) included.
static bool allTypeArgs(ArrayRef<TemplateArgument> Args,
                        llvm::function_ref<bool(QualType)> F) {
  for (const TemplateArgument &A : Args) {
    if (A.getKind() == TemplateArgument::Pack) {
      if (!allTypeArgs(A.pack_elements(), F))
        return false;
    } else if (A.getKind() == TemplateArgument::Type && !F(A.getAsType())) {
      return false;
    }
  }
  return true;
}

// One thread may own it and hand it to another. UnderConst: it is reached
// through const, so nothing in it may hand out a mutable reference (a const
// unique_ptr<T> still gives T&).
static bool isSendType(QualType T, SendSeen &Seen, bool UnderConst) {
  T = T.getCanonicalType();
  if (T->isReferenceType() || T->isPointerType() || T->isMemberPointerType())
    return false;
  if (const auto *AT = dyn_cast<ConstantArrayType>(T.getTypePtr()))
    return isSendType(AT->getElementType(), Seen, UnderConst);
  // void holds nothing (the argument of safe::task<void>).
  if (T->isScalarType() || T->isVoidType())
    return true;
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD)
    return false;
  if (!Seen.insert(QualType(T.getTypePtr(), UnderConst ? Qualifiers::Const : 0)
                       .getAsOpaquePtr())
           .second)
    return true;
  StringRef N = stdRecordName(T);
  const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
  std::optional<SafeCXXThreadAttr::ThreadKind> Kind = libraryThreadKind(RD);
  // What a std::function or std::any holds is erased: it may share mutable
  // state (a shared_ptr<T>) with this thread.
  if (Kind == SafeCXXThreadAttr::NotSend)
    return false;
  // A shared owner (shared_ptr, weak_ptr) is Send if what it shares is Sync.
  // A thread that holds shared ownership of its own jthread is never
  // joined: it runs on past main while statics are destroyed.
  if (Kind == SafeCXXThreadAttr::SharedOwner)
    return CTSD && CTSD->getTemplateArgs().size() &&
           CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
           [&] {
             llvm::SmallPtrSet<const void *, 8> JSeen;
             return !containsJThread(CTSD->getTemplateArgs()[0].getAsType(),
                                     JSeen);
           }() &&
           isSyncType(CTSD->getTemplateArgs()[0].getAsType(), Seen);
  if (isMonitorClass(RD))
    return true;
  // What an __unsafe class shares, and with whom, is not checked.
  if (lifetimes::isSafeCXXTrustedClass(RD))
    return false;
  // Marked Send or Sync: what its fields hold does not matter, but values of
  // its type arguments still move with it.
  if (Kind == SafeCXXThreadAttr::Send || Kind == SafeCXXThreadAttr::Sync)
    return !CTSD ||
           allTypeArgs(CTSD->getTemplateArgs().asArray(), [&](QualType A) {
             return isSendType(A, Seen, UnderConst);
           });
  if (isInStd(RD)) {
    // Library types own what their type arguments say they hold.
    if (containsBorrow(T))
      return false;
    if (!CTSD)
      return true;
    return allTypeArgs(CTSD->getTemplateArgs().asArray(), [&](QualType A) {
      if (UnderConst && N == "unique_ptr" &&
          !A.getCanonicalType().isConstQualified())
        return false;
      return isSendType(A, Seen, UnderConst);
    });
  }
  RD = RD->getDefinition();
  if (!RD)
    return false;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (!isSendType(B.getType(), Seen, UnderConst))
      return false;
  for (const FieldDecl *F : RD->fields())
    if (!isSendType(F->getType(), Seen, UnderConst))
      return false;
  return true;
}

static bool isSendType(QualType T) {
  llvm::SmallPtrSet<const void *, 8> Seen;
  return isSendType(T, Seen, /*UnderConst=*/false);
}

// std::make_shared<T>(...) or std::allocate_shared, used as is.
static bool isFreshMakeShared(const Expr *E) {
  const auto *CE = dyn_cast<CallExpr>(E->IgnoreImplicit()->IgnoreParens());
  const FunctionDecl *FD = CE ? CE->getDirectCallee() : nullptr;
  return FD && isInStd(FD) && FD->getIdentifier() &&
         (FD->getName() == "make_shared" || FD->getName() == "allocate_shared");
}

static bool typeMentionsJThread(QualType T, unsigned Depth = 0) {
  if (T.isNull())
    return false;
  // Too deep to follow: assume it does.
  if (Depth > 64)
    return true;
  T = T.getNonReferenceType().getCanonicalType();
  if (const auto *PT = T->getAs<PointerType>())
    return typeMentionsJThread(PT->getPointeeType(), Depth + 1);
  if (stdRecordName(T) == "jthread")
    return true;
  if (const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
          T->getAsCXXRecordDecl()))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          typeMentionsJThread(A.getAsType(), Depth + 1))
        return true;
  return false;
}

// A library function that may build a std::jthread from its arguments:
// one of its own template arguments, or its class's, names jthread.
static bool mentionsJThread(const FunctionDecl *FD) {
  if (const TemplateArgumentList *TA = FD->getTemplateSpecializationArgs())
    for (const TemplateArgument &A : TA->asArray())
      if (A.getKind() == TemplateArgument::Type &&
          typeMentionsJThread(A.getAsType()))
        return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(
          FD->getDeclContext()))
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
      if (A.getKind() == TemplateArgument::Type &&
          typeMentionsJThread(A.getAsType()))
        return true;
  return false;
}

static bool isGrowingIterator(StringRef N) {
  return N == "back_insert_iterator" || N == "front_insert_iterator" ||
         N == "insert_iterator" || N == "ostream_iterator" ||
         N == "ostreambuf_iterator";
}

// The library's iterator for vector, string, array and span, which -fsafe-cxx
// relies on to check its own bounds at run time. This depends on the library,
// not the standard:
//  - libc++ with the bounded-iterator ABI that -fsafe-cxx turns on
//    (InitPreprocessor.cpp): __bounded_iter, __static_bounded_iter
//    (std::array), __capacity_aware_iterator. These check.
// libstdc++'s __gnu_cxx::__normal_iterator does not check, so it is not
// listed: code that relies on these checks stays rejected under libstdc++.
static bool isLibraryBoundedIterator(QualType T) {
  const auto *RD = T.getNonReferenceType()->getAsCXXRecordDecl();
  if (!RD || !RD->getIdentifier() || !lifetimes::isInStlNamespace(RD))
    return false;
  StringRef N = RD->getName();
  return N == "__bounded_iter" || N == "__static_bounded_iter" ||
         N == "__capacity_aware_iterator";
}

static bool isUncheckedStdIterator(QualType T) {
  if (!lifetimes::isLibraryIteratorType(T) || isLibraryBoundedIterator(T))
    return false;
  StringRef N = stdRecordName(T);
  if (isGrowingIterator(N))
    return false;
  if (N == "reverse_iterator" || N == "move_iterator" ||
      N == "counted_iterator") {
    const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(
        T.getNonReferenceType()->getAsCXXRecordDecl());
    return !CTSD || CTSD->getTemplateArgs().size() == 0 ||
           CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type ||
           isUncheckedStdIterator(CTSD->getTemplateArgs()[0].getAsType());
  }
  return true;
}

// The iterator type of a range argument: a C array's element pointer, or
// what the class's begin() returns for an argument of that constness.
static QualType rangeIteratorType(ASTContext &Ctx, QualType T) {
  QualType Obj = T.getNonReferenceType();
  if (const ArrayType *AT = Ctx.getAsArrayType(Obj))
    return Ctx.getPointerType(AT->getElementType());
  const auto *RD = Obj->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition())
    return QualType();
  DeclarationName Begin = &Ctx.Idents.get("begin");
  bool Const = Obj.isConstQualified();
  QualType Found;
  llvm::SmallVector<const CXXRecordDecl *, 4> Work{RD->getDefinition()};
  while (!Work.empty() && Found.isNull()) {
    const CXXRecordDecl *C = Work.pop_back_val();
    for (const NamedDecl *ND : C->lookup(Begin)) {
      const auto *MD = dyn_cast<CXXMethodDecl>(ND);
      if (!MD || MD->isStatic() || MD->getNumParams() != 0 ||
          (Const && !MD->isConst()))
        continue;
      // A non-const object calls the non-const overload when there is one.
      if (Found.isNull() || MD->isConst() == Const)
        Found = MD->getReturnType();
    }
    for (const CXXBaseSpecifier &B : C->bases())
      if (const auto *BR = B.getType()->getAsCXXRecordDecl();
          BR && BR->hasDefinition())
        Work.push_back(BR->getDefinition());
  }
  return Found;
}

// Whether a value of R holds a value of type It: is one, or a library class
// (in_found_result, pair, subrange) has one among its type arguments.
static bool resultHoldsType(QualType R, QualType It, unsigned Depth = 0) {
  R = R.getNonReferenceType().getCanonicalType().getUnqualifiedType();
  if (R == It.getCanonicalType().getUnqualifiedType())
    return true;
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      R->getAsCXXRecordDecl());
  if (!CTSD || !isInStd(CTSD))
    return false;
  // Too deep to follow: assume it holds one.
  if (Depth > 16)
    return true;
  for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray())
    if (A.getKind() == TemplateArgument::Type &&
        resultHoldsType(A.getAsType(), It, Depth + 1))
      return true;
  return false;
}

// ---- The allowlist -------------------------------------------------------
// Safe C++ accepts only what is listed here: statements, expressions, casts,
// library types and library functions the checker understands. Everything
// else is an error until it is audited and added. A missing entry is a false
// positive; a construct the checker does not understand would be a hole.

// What Safe C++ does with each statement and expression kind: every kind in
// StmtNodes.td is classified once, with the reason, in SafeCXXKinds.def. The
// switch has no default and -Wswitch is an error here, so a kind added
// upstream fails the build until someone decides what Safe C++ does with it;
// a misspelled, abstract or doubled entry fails it too.
enum class KindStatus {
  Modeled,         // the borrow checker follows it
  Merge,           // modeled, and borrows meet there: overlap-checked or refused
  Irrelevant,      // it cannot carry or create a borrow
  Refused,         // never accepted
  RefusedOwn,      // a BanVisitor visitor refuses it with its own message
  RefusedIfBorrow, // the borrow checker does not follow it: accepted only
                   // where it is a prvalue whose type cannot hold a borrow
  NotCxx,          // another language's kind
};
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
static std::pair<KindStatus, StringRef> kindStatus(Stmt::StmtClass C) {
  switch (C) {
  case Stmt::NoStmtClass:
    break;
#define SAFE_CXX_KIND(Kind, Status, Fix, Why)                                  \
  case Stmt::Kind##Class:                                                      \
    return {KindStatus::Status, Fix};
#include "clang/Sema/SafeCXXKinds.def"
  }
  return {KindStatus::Refused, ""};
}
#pragma GCC diagnostic pop

static bool isAllowedCast(CastKind K) {
  switch (K) {
  case CK_NoOp:
  case CK_LValueToRValue:
  case CK_IntegralCast:
  case CK_IntegralToBoolean:
  case CK_IntegralToFloating:
  case CK_FloatingToIntegral:
  case CK_FloatingToBoolean:
  case CK_FloatingCast:
  case CK_BooleanToSignedIntegral:
  case CK_ArrayToPointerDecay:
  case CK_FunctionToPointerDecay:
  case CK_NullToPointer:
  case CK_NullToMemberPointer:
  case CK_PointerToBoolean:
  case CK_MemberPointerToBoolean:
  case CK_DerivedToBase:
  case CK_UncheckedDerivedToBase:
  case CK_Dynamic:
  case CK_ConstructorConversion:
  case CK_UserDefinedConversion:
  case CK_ToVoid:
  case CK_Dependent:
  // std::move and friends are builtins; any other builtin is refused by the
  // library list.
  case CK_BuiltinFnToFnPtr:
  // Refused with their own message elsewhere.
  case CK_BaseToDerived:
  case CK_BitCast:
    return true;
  default:
    return false;
  }
}

// Library types that may appear in Safe C++ code. The list is explicit,
// iterator types included: a library type is reviewed before it is allowed,
// never let in because its name looks like an iterator's.
static bool isAllowedStdType(StringRef N) {
  static const llvm::StringSet<> Names = {"function",
                                          // holds a weak_ptr to the object
                                          "enable_shared_from_this",
                                          "bad_function_call",
                                          "any",
                                          "bad_any_cast",
                                          "jthread",
                                          "stop_token",
                                          "mutex",
                                          "scoped_lock",
                                          "lock_guard",
                                          "unique_lock",
                                          "atomic",
                                          "condition_variable",
                                          "condition_variable_any",
                                          "basic_string",
                                          "basic_string_view",
                                          // a compile-time-checked format literal
                                          "basic_format_string",
                                          "char_traits",
                                          "allocator",
                                          // std::pmr's: a view of its resource
                                          // (checkPmrResourceArg)
                                          "polymorphic_allocator",
                                          // std::pmr's resources: the arenas
                                          // borrow, and are borrowed by, what
                                          // checkPmrResourceArg allows
                                          "memory_resource",
                                          "monotonic_buffer_resource",
                                          "unsynchronized_pool_resource",
                                          "synchronized_pool_resource",
                                          "vector",
                                          "array",
                                          "span",
                                          "unique_ptr",
                                          "default_delete",
                                          "shared_ptr",
                                          "weak_ptr",
                                          "optional",
                                          "nullopt_t",
                                          // value(), operator* and error() are
                                          // checked by libc++'s hardening
                                          "expected",
                                          "unexpected",
                                          "unexpect_t",
                                          "bad_expected_access",
                                          "source_location",
                                          "variant",
                                          "monostate",
                                          "pair",
                                          "tuple",
                                          "map",
                                          "set",
                                          "multimap",
                                          "multiset",
                                          "unordered_map",
                                          "unordered_set",
                                          "deque",
                                          "list",
                                          "queue",
                                          "stack",
                                          "priority_queue",
                                          "less",
                                          "greater",
                                          "less_equal",
                                          "greater_equal",
                                          "equal_to",
                                          "not_equal_to",
                                          "hash",
                                          "plus",
                                          "minus",
                                          "multiplies",
                                          "identity",
                                          "exception",
                                          "runtime_error",
                                          "logic_error",
                                          "invalid_argument",
                                          "out_of_range",
                                          "length_error",
                                          "domain_error",
                                          "range_error",
                                          "overflow_error",
                                          "underflow_error",
                                          "bad_alloc",
                                          "bad_weak_ptr",
                                          "bad_variant_access",
                                          "bad_optional_access",
                                          "bad_cast",
                                          // std::ios_base::failure
                                          "failure",
                                          // shares the thrown object: not-send in
                                          // safecxx-std.apinotes
                                          "exception_ptr",
                                          "basic_ostream",
                                          "basic_istream",
                                          "basic_iostream",
                                          "basic_ostringstream",
                                          "basic_istringstream",
                                          "basic_stringstream",
                                          // files: owned by one thread; a raw pointer
                                          // argument (read, write, get) is held to the
                                          // pointer and length rules
                                          "basic_ifstream",
                                          "basic_ofstream",
                                          "basic_fstream",
                                          // std::filesystem: paths are owned strings;
                                          // directory iterators only in range-for
                                          "path",
                                          "directory_entry",
                                          "file_status",
                                          "space_info",
                                          "filesystem_error",
                                          "error_code",
                                          "error_condition",
                                          // generic_category().message(e) is a std::string made
                                          // with strerror_r, safe across threads (strerror is not)
                                          "error_category",
                                          "system_error",
                                          "basic_ios",
                                          "ios_base",
                                          "locale",
                                          "duration",
                                          "time_point",
                                          // <chrono> calendar values: an invalid
                                          // date gives an unspecified sys_days,
                                          // and ok() tells
                                          "year",
                                          "month",
                                          "day",
                                          "year_month",
                                          "month_day",
                                          "year_month_day",
                                          "steady_clock",
                                          "system_clock",
                                          "high_resolution_clock",
                                          "ratio",
                                          "numeric_limits",
                                          "initializer_list",
                                          "bitset",
                                          "complex",
                                          "mersenne_twister_engine",
                                          "uniform_int_distribution",
                                          "uniform_real_distribution",
                                          "normal_distribution",
                                          "random_device",
                                          "in_place_t",
                                          "in_place_type_t",
                                          "in_place_index_t",
                                          "integral_constant",
                                          // the public iterator types in use; a
                                          // container's own iterator is a
                                          // reserved name (__bounded_iter,
                                          // __wrap_iter, __tree_iterator)
                                          "reverse_iterator",
                                          "move_iterator",
                                          "back_insert_iterator",
                                          "ostream_iterator",
                                          // only as a range-for range
                                          // (isLibraryIteratorType)
                                          "directory_iterator",
                                          "recursive_directory_iterator",
                                          "insert_return_type",
                                          "strong_ordering",
                                          "weak_ordering",
                                          "partial_ordering"};
  // Library internals are reachable only through the types above (a map's
  // node, node_type, vector<bool>::reference). The gates need them
  // (vector::iterator is __bounded_iter or __wrap_iter, optional's storage
  // bases, a map's __tree_node), and their spelling changes between libc++
  // versions, so they are allowed by their reserved name, not listed.
  return Names.contains(N) || isReservedName(N);
}

// The std::pmr arenas checked code may build and hand to a container.
static bool isPmrArenaName(StringRef N) {
  return N == "monotonic_buffer_resource" ||
         N == "unsynchronized_pool_resource" ||
         N == "synchronized_pool_resource";
}

// A std::pmr container takes its memory resource from a memory_resource*
// or polymorphic_allocator argument, and borrows it (polymorphic_allocator
// is a view): the lifetime checker keeps the container from outliving the
// resource (safe-c-lean SafeCxx/Pmr.lean). It can follow only a resource
// whose source it sees, so the argument must be one of
//  - a direct call of get_default_resource() or new_delete_resource(),
//    which live as long as the program, or the allocator's default;
//  - &a for a local arena a (not static: an arena is not thread-safe);
//  - a memory_resource* parameter marked [[clang::lifetimebound]], whose
//    callers are held to this same rule.
// The same holds for an arena's upstream resource. Anything else may be an
// arena the container would outlive. ArenaAddrs collects the accepted &a.
static void checkPmrResourceArg(Sema &S, const Expr *A,
                                llvm::SmallPtrSetImpl<const Expr *> &ArenaAddrs) {
  QualType T = A->getType().getNonReferenceType();
  auto IsStd = [](QualType Q, StringRef Name) {
    return stdRecordName(Q) == Name;
  };
  bool Resource = T->isPointerType() &&
                  IsStd(T->getPointeeType(), "memory_resource");
  if (!Resource && !IsStd(T, "polymorphic_allocator"))
    return;
  const Expr *E = A;
  while (true) {
    E = E->IgnoreParens();
    if (isa<CXXDefaultArgExpr>(E))
      return;
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
      E = M->getSubExpr();
    else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
      E = B->getSubExpr();
    else if (const auto *C = dyn_cast<CastExpr>(E);
             C && (C->getCastKind() == CK_NoOp ||
                   C->getCastKind() == CK_ConstructorConversion ||
                   C->getCastKind() == CK_LValueToRValue ||
                   // &arena to memory_resource*
                   C->getCastKind() == CK_DerivedToBase ||
                   C->getCastKind() == CK_UncheckedDerivedToBase))
      E = C->getSubExpr();
    else if (const auto *CE = dyn_cast<CXXConstructExpr>(E);
             CE && IsStd(CE->getType(), "polymorphic_allocator") &&
             CE->getNumArgs() <= 1 &&
             !CE->getConstructor()->isCopyOrMoveConstructor()) {
      // polymorphic_allocator() takes the default resource;
      // polymorphic_allocator(r) takes r.
      if (CE->getNumArgs() == 0)
        return;
      E = CE->getArg(0);
    } else
      break;
  }
  if (const auto *Call = dyn_cast<CallExpr>(E))
    if (const FunctionDecl *Callee = Call->getDirectCallee();
        Callee && Callee->getIdentifier() && lifetimes::isInStd(Callee) &&
        (Callee->getName() == "get_default_resource" ||
         Callee->getName() == "new_delete_resource"))
      return;
  if (const auto *U = dyn_cast<UnaryOperator>(E); U && U->getOpcode() == UO_AddrOf)
    if (const auto *D = dyn_cast<DeclRefExpr>(U->getSubExpr()->IgnoreParens()))
      if (const auto *V = dyn_cast<VarDecl>(D->getDecl());
          V && V->hasLocalStorage() && !V->getType()->isReferenceType() &&
          isPmrArenaName(stdRecordName(V->getType()))) {
        ArenaAddrs.insert(U);
        return;
      }
  if (const auto *D = dyn_cast<DeclRefExpr>(E))
    if (const auto *P = dyn_cast<ParmVarDecl>(D->getDecl());
        P && P->hasAttr<LifetimeBoundAttr>() && P->getType()->isPointerType() &&
        IsStd(P->getType()->getPointeeType(), "memory_resource"))
      return;
  refuse(S, A->getBeginLoc(), Rule::PmrResourceNotDefault);
}

// Where a std::pmr container's resource is fixed for its whole life: a
// local container (not a reference) is on the resource it was built with,
// as assignment, clear() and a swap of equal resources keep it. Null when
// the checker cannot tell; the default resource is a distinct marker.
static const void *const PmrDefault = &PmrDefault;

// The resource a memory_resource* or polymorphic_allocator argument names:
// the default one, a local arena (its declaration), or null.
static const void *pmrResourceOfArg(const Expr *A) {
  while (true) {
    A = A->IgnoreParens();
    if (isa<CXXDefaultArgExpr>(A))
      return PmrDefault;
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(A))
      A = M->getSubExpr();
    else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(A))
      A = B->getSubExpr();
    else if (const auto *C = dyn_cast<CastExpr>(A))
      A = C->getSubExpr();
    else if (const auto *AC = dyn_cast<CXXConstructExpr>(A);
             AC && stdRecordName(AC->getType()) == "polymorphic_allocator" &&
             AC->getNumArgs() <= 1 &&
             !AC->getConstructor()->isCopyOrMoveConstructor()) {
      if (AC->getNumArgs() == 0)
        return PmrDefault;
      A = AC->getArg(0);
    } else
      break;
  }
  if (const auto *Call = dyn_cast<CallExpr>(A))
    if (const FunctionDecl *Callee = Call->getDirectCallee();
        Callee && Callee->getIdentifier() && lifetimes::isInStd(Callee) &&
        (Callee->getName() == "get_default_resource" ||
         Callee->getName() == "new_delete_resource"))
      return PmrDefault;
  if (const auto *U = dyn_cast<UnaryOperator>(A);
      U && U->getOpcode() == UO_AddrOf)
    if (const auto *D = dyn_cast<DeclRefExpr>(U->getSubExpr()->IgnoreParens()))
      return D->getDecl()->getCanonicalDecl();
  return nullptr;
}
static const void *pmrResourceOf(const Expr *E, unsigned Depth = 0) {
  if (!E || Depth > 8)
    return nullptr;
  E = E->IgnoreParenImpCasts();
  while (true) {
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
      E = M->getSubExpr()->IgnoreParenImpCasts();
    else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
      E = B->getSubExpr()->IgnoreParenImpCasts();
    else if (const auto *EW = dyn_cast<ExprWithCleanups>(E))
      E = EW->getSubExpr()->IgnoreParenImpCasts();
    else
      break;
  }
  if (const auto *D = dyn_cast<DeclRefExpr>(E)) {
    const auto *V = dyn_cast<VarDecl>(D->getDecl());
    if (!V || isa<ParmVarDecl>(V) || !V->hasLocalStorage() ||
        V->getType()->isReferenceType())
      return nullptr;
    return pmrResourceOf(V->getInit(), Depth + 1);
  }
  const auto *CE = dyn_cast<CXXConstructExpr>(E);
  if (!CE)
    return nullptr;
  const CXXConstructorDecl *Ctor = CE->getConstructor();
  if (Ctor->isCopyConstructor())
    return PmrDefault;
  if (Ctor->isMoveConstructor())
    return pmrResourceOf(CE->getArg(0), Depth + 1);
  // The resource is the last memory_resource* or allocator argument.
  for (unsigned I = CE->getNumArgs(); I-- > 0;) {
    const Expr *A = CE->getArg(I);
    QualType T = A->getType().getNonReferenceType();
    if ((T->isPointerType() &&
         stdRecordName(T->getPointeeType()) == "memory_resource") ||
        stdRecordName(T) == "polymorphic_allocator")
      return pmrResourceOfArg(A);
  }
  // No resource argument: the default one.
  return PmrDefault;
}

// A std container whose allocator is std::pmr's.
static bool isPmrContainer(QualType T) {
  const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      T.getNonReferenceType()->getAsCXXRecordDecl());
  return CTSD && lifetimes::isInStd(CTSD) &&
         llvm::any_of(CTSD->getTemplateArgs().asArray(),
                      [](const TemplateArgument &A) {
                        return A.getKind() == TemplateArgument::Type &&
                               stdRecordName(A.getAsType()) ==
                                   "polymorphic_allocator";
                      });
}

// Whether E, a value that builds or enters a std::pmr field not marked
// [[clang::lifetime]] (or a by-value parameter of one), is on the default
// resource. Such a field borrows nothing (isSafeCXXPmrDefaultField), so
// whatever builds it must not be on an arena: a fresh container with no
// resource or the default one, a copy (it takes the default resource), a
// move of something on it, or a function's result when nothing it was lent
// was an arena (the lifetime checker refuses to return a borrow of a local
// or of a parameter not marked lifetimebound).
static bool isPmrDefaultExpr(const Expr *E, unsigned Depth = 0) {
  if (!E || Depth > 16)
    return false;
  E = E->IgnoreParenImpCasts();
  if (const auto *D = dyn_cast<CXXDefaultInitExpr>(E))
    return isPmrDefaultExpr(D->getExpr(), Depth + 1);
  if (const auto *D = dyn_cast<CXXDefaultArgExpr>(E))
    return isPmrDefaultExpr(D->getExpr(), Depth + 1);
  if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
    return isPmrDefaultExpr(M->getSubExpr(), Depth + 1);
  if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
    return isPmrDefaultExpr(B->getSubExpr(), Depth + 1);
  if (const auto *W = dyn_cast<ExprWithCleanups>(E))
    return isPmrDefaultExpr(W->getSubExpr(), Depth + 1);
  if (const auto *C = dyn_cast<ExplicitCastExpr>(E))
    return isPmrDefaultExpr(C->getSubExpr(), Depth + 1);
  if (const auto *C = dyn_cast<ConditionalOperator>(E))
    return isPmrDefaultExpr(C->getTrueExpr(), Depth + 1) &&
           isPmrDefaultExpr(C->getFalseExpr(), Depth + 1);
  // A value that holds no std::pmr container at all.
  if (!lifetimes::containsSafeCXXBorrow(E->getType()) &&
      !isPmrContainer(E->getType()))
    return true;
  if (const auto *D = dyn_cast<DeclRefExpr>(E)) {
    const auto *V = dyn_cast<VarDecl>(D->getDecl());
    if (!V || V->getType()->isReferenceType())
      return false;
    // A by-value parameter: its callers are held to this rule.
    if (const auto *P = dyn_cast<ParmVarDecl>(V))
      return !P->hasAttr<LifetimeBoundAttr>();
    // A local pmr container stays on the resource it was built with.
    return V->hasLocalStorage() && isPmrContainer(V->getType()) &&
           isPmrDefaultExpr(V->getInit(), Depth + 1);
  }
  // A field of an object: on the default resource unless marked
  // [[clang::lifetime]]; an element of a std::pmr container is on its
  // container's resource.
  if (const auto *M = dyn_cast<MemberExpr>(E))
    if (const auto *F = dyn_cast<FieldDecl>(M->getMemberDecl()))
      return lifetimes::isSafeCXXPmrDefaultField(F);
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E)) {
    const CXXConstructorDecl *Ctor = CE->getConstructor();
    if (isPmrContainer(CE->getType())) {
      if (Ctor->isCopyConstructor())
        return true;
      if (Ctor->isMoveConstructor())
        return isPmrDefaultExpr(CE->getArg(0), Depth + 1);
      // Elements are rebuilt on the container's resource; only the
      // resource argument matters.
      return pmrResourceOf(CE) == PmrDefault;
    }
    for (const Expr *A : CE->arguments())
      if (!isPmrDefaultExpr(A, Depth + 1))
        return false;
    return true;
  }
  if (const auto *IL = dyn_cast<InitListExpr>(E)) {
    for (const Expr *A : IL->inits())
      if (!isPmrDefaultExpr(A, Depth + 1))
        return false;
    return true;
  }
  if (const auto *Call = dyn_cast<CallExpr>(E)) {
    const FunctionDecl *FD = Call->getDirectCallee();
    if (!FD)
      return false;
    // std::move(x), std::forward<T>(x), and an element of a std::pmr
    // container (v[i], v.front(), *it is not followed): x's resource.
    if (FD->getIdentifier() && lifetimes::isInStd(FD) &&
        (FD->getName() == "move" || FD->getName() == "forward") &&
        Call->getNumArgs() == 1)
      return isPmrDefaultExpr(Call->getArg(0), Depth + 1);
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && E->isGLValue() && isPmrContainer(MD->getThisType()->getPointeeType())) {
      const Expr *Obj = isa<CXXMemberCallExpr>(Call)
                            ? cast<CXXMemberCallExpr>(Call)->getImplicitObjectArgument()
                            : Call->getArg(0);
      return isPmrDefaultExpr(Obj, Depth + 1);
    }
    if (E->isGLValue())
      return false;
    // A result by value: on an arena only if an argument lent one. The
    // checker refuses returning a borrow of anything else.
    for (const Expr *A : Call->arguments()) {
      QualType T = A->getType().getNonReferenceType();
      if (T->isPointerType() &&
          stdRecordName(T->getPointeeType()) == "memory_resource") {
        if (pmrResourceOfArg(A) != PmrDefault)
          return false;
        continue;
      }
      if (!isPmrDefaultExpr(A, Depth + 1))
        return false;
    }
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(Call))
      return isPmrDefaultExpr(MC->getImplicitObjectArgument(), Depth + 1);
    return true;
  }
  return false;
}

static void banStdType(Sema &S, SourceLocation Loc, const DisallowedStd &D) {
  if (D.IsName && D.Fix == PmrOfBorrowsFix)
    return refuse(S, Loc, Rule::PmrContainerOfBorrows);
  // A reader lock does not stop a method from writing what other readers
  // read; safe::synchronized hands readers only a const reference.
  if (D.IsName && (D.Text == "shared_mutex" || D.Text == "shared_lock" ||
                   D.Text == "shared_timed_mutex")) {
    ban(S, Rule::ReaderLock, Loc, ("std::" + D.Text).str(),
        "a method holding a reader lock could still write what other readers "
        "read; use safe::synchronized<T> from <safe/synchronized.hpp> (or "
        "safe::guarded<T>)");
    return;
  }
  if (D.IsName && D.Fix == DisallowedStd().Fix)
    return refuse(S, Loc, Rule::NotOnLibraryList,
                  {("'std::" + D.Text + "'").str(), ""});
  ban(S, Rule::NotOnLibraryList, Loc, D.IsName ? ("std::" + D.Text).str() : D.Text.str(), D.Fix);
}

// The first library type in T (through pointers, references, arrays and
// template arguments) that is not on the list. Checked records go in Ok:
// each container repeats its element type in its allocator (and a map its
// key in its comparator), so without it the walk is exponential in the
// nesting, and the depth bound would count those repeats.
static DisallowedStd disallowedStdType(QualType T, unsigned Depth,
                                       llvm::SmallPtrSetImpl<const Type *> &Ok) {
  T = T.getCanonicalType().getNonReferenceType();
  while (T->isPointerType() || T->isArrayType())
    T = T->isPointerType() ? T->getPointeeType()
                           : QualType(T->getArrayElementTypeNoTypeQual(), 0);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || Ok.contains(T.getTypePtr()))
    return {};
  // A template argument list is finite, so the walk ends anyway; the bound
  // keeps a type built by template recursion from exhausting the stack.
  if (Depth > 64)
    return {"a type nested too deeply to check", false,
            "name an inner level with a struct of your own"};
  StringRef N = stdRecordName(RD);
  if (!N.empty() && !isAllowedStdType(N))
    return {N, true};
  // Its resource is checked only where a std::pmr container is built from
  // it; held on its own it could come from anywhere.
  if (Depth == 0 && N == "polymorphic_allocator")
    return {N, true,
            "use it only as a std::pmr container's allocator, through the "
            "container"};
  // A std::pmr container carries one borrow, of its resource; elements
  // that borrow too are not followed (getSafeCXXContainedView gives none).
  if (N != "polymorphic_allocator" &&
      isPmrContainer(T) &&
      lifetimes::getSafeCXXContainedView(T).isNull())
    return {N, true, PmrOfBorrowsFix};
  // A call through a std::function ties its result to the function object
  // alone, not to the arguments it was given.
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      CTSD && N == "function" && CTSD->getTemplateArgs().size() == 1 &&
      CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type)
    if (const auto *FPT =
            CTSD->getTemplateArgs()[0].getAsType()->getAs<FunctionProtoType>();
        FPT && containsBorrow(FPT->getReturnType()))
      return {"std::function returning a reference, pointer or view"};
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD)) {
    // A string, view or stream takes its traits and allocator from us only
    // if they are the library's own.
    bool TraitsUser = N == "basic_string" || N == "basic_string_view" ||
                      N.starts_with("basic_");
    unsigned Pos = 0;
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Type) {
        if (DisallowedStd Bad =
                disallowedStdType(A.getAsType(), Depth + 1, Ok))
          return Bad;
        if (TraitsUser && Pos > 0 && A.getAsType()->getAsCXXRecordDecl() &&
            stdRecordName(A.getAsType()).empty())
          return {"std::char_traits or std::allocator of our own", false,
                  "use the library's own"};
      }
      ++Pos;
    }
  }
  Ok.insert(T.getTypePtr());
  return {};
}

static DisallowedStd disallowedStdType(QualType T) {
  llvm::SmallPtrSet<const Type *, 16> Ok;
  return disallowedStdType(T, 0, Ok);
}

// Library functions that may be called (by name; members of allowed types
// are allowed with their type, and operators with their operand types).
static bool isAllowedLibraryFunctionName(StringRef N) {
  static const llvm::StringSet<> Names = {
      // utility
      "move", "forward", "swap", "exchange", "as_const", "min", "max", "minmax",
      "clamp", "make_pair", "make_tuple", "make_optional", "make_unique",
      "make_shared", "any_cast", "get", "get_if", "holds_alternative", "visit",
      "to_string", "stoi", "stol", "stoll", "stoul", "stoull", "stof", "stod",
      "stold", "getline", "size", "ssize", "empty", "begin", "end", "cbegin",
      "cend", "rbegin", "rend", "hash", "gcd", "lcm", "midpoint", "cmp_less",
      "cmp_equal", "cmp_not_equal", "cmp_greater", "cmp_less_equal",
      "cmp_greater_equal", "in_range", "to_integer",
      // std::pmr: the resources that live as long as the program, and only
      // as a container's argument (checkPmrResourceArg). Not
      // set_default_resource: it would change what they hand out.
      "get_default_resource", "new_delete_resource",
      // RTTI-checked: an empty shared_ptr on a mismatch, keeps const. Not
      // static_, const_ or reinterpret_pointer_cast.
      "dynamic_pointer_cast",
      // <thread>: std::this_thread
      "sleep_for", "sleep_until", "yield", "get_id",
      // <format>, <print>: the format string is checked against the arguments
      // at compile time, and print formats into a buffer, then writes it with
      // the FILE locked, as printf does (std::cout's << shares unlocked state).
      "format", "print", "println",
      // algorithms (also as std::ranges::...)
      "sort", "stable_sort", "partial_sort", "nth_element", "find", "find_if",
      "find_if_not", "count", "count_if", "any_of", "all_of", "none_of",
      "for_each", "transform", "copy", "copy_if", "fill", "generate", "reverse",
      // swaps two elements through iterators the library bounds-checks
      "iter_swap", "rotate", "unique", "remove", "remove_if", "replace",
      "replace_if", "accumulate", "reduce", "iota", "min_element",
      "max_element", "minmax_element", "lower_bound", "upper_bound",
      "equal_range", "binary_search", "is_sorted", "erase", "erase_if", "equal",
      "mismatch", "contains", "fold_left",
      // one whole range: read it, or permute it in place
      "adjacent_find", "is_sorted_until", "is_partitioned", "partition_point",
      "partition", "stable_partition", "find_end", "find_first_of",
      "is_permutation", "make_heap", "is_heap",
      // read their input, write only through the output iterator
      "rotate_copy", "reverse_copy", "remove_copy", "remove_copy_if",
      "replace_copy", "replace_copy_if", "unique_copy", "merge", "set_union",
      "set_intersection", "set_difference", "set_symmetric_difference",
      "lexicographical_compare", "includes", "shuffle",
      // <cmath>, <cstdlib>, <cctype>
      "abs", "labs", "llabs", "fabs", "sqrt", "cbrt", "pow", "exp", "exp2",
      "log", "log2", "log10", "sin", "cos", "tan", "asin", "acos", "atan",
      "atan2", "sinh", "cosh", "tanh", "hypot", "floor", "ceil", "round",
      "lround", "llround", "trunc", "fmod", "remainder", "fmin", "fmax",
      "copysign", "nextafter", "nexttoward", "fma", "ldexp", "isnan", "isinf",
      "isfinite", "signbit", "isnormal", "fpclassify", "isgreater",
      "isgreaterequal", "isless", "islessequal", "islessgreater", "isunordered",
      "nearbyint", "rint", "scalbn", "scalbln", "lerp", "isalpha", "isdigit",
      "isalnum", "isspace", "isupper", "islower", "isxdigit", "ispunct",
      "isprint", "iscntrl", "toupper", "tolower",
      // <complex>: values in, values out. Not polar: it is undefined for a
      // negative or NaN radius.
      "conj", "arg", "norm", "proj",
      // <bit> on unsigned integers, defined for every value. Not bit_ceil
      // (undefined when the result does not fit).
      "has_single_bit", "popcount", "countl_zero", "countr_zero", "countl_one",
      "countr_one", "bit_width", "bit_floor", "rotl", "rotr",
      // Only between types every bit pattern of which is a value (checked
      // separately): not bool, an enum or a pointer.
      "bit_cast",
      // <span>: read-only bytes of plain elements (checked separately). Not
      // as_writable_bytes.
      "as_bytes",
      // C library, on c_str() and literals only (checked separately)
      "printf", "fprintf", "puts", "putchar", "fputs", "strlen", "strcmp",
      "strtol", "strtoll", "strtoul", "strtoull", "strtod", "strtof", "atoi",
      "atol", "atoll", "atof", "abort", "time", "clock",
      // std::filesystem (paths are owned strings; errors throw or go to an
      // std::error_code&)
      "exists", "is_directory", "is_regular_file", "file_size",
      "create_directory", "create_directories", "remove_all", "rename",
      "temp_directory_path", "copy_file", "is_empty", "absolute", "status",
      "symlink_status", "is_symlink", "last_write_time", "read_symlink",
      "canonical", "weakly_canonical", "relative", "proximate",
      // only as an if condition variable (checked separately)
      "getenv",
      // POSIX sockets and file descriptors: a descriptor is a number, and a
      // pointer argument is refused and names the safe-cxx-std replacement
      // (posixReplacement)
      "socket", "setsockopt", "bind", "connect", "listen", "accept", "close",
      "shutdown", "htons", "htonl", "ntohs", "ntohl", "inet_pton", "send",
      "recv", "read", "write", "getsockopt", "getpeername", "getsockname",
      "inet_ntop", "poll",
      // fcntl with F_GETFL or F_SETFL and integer arguments, signal with
      // SIGPIPE and SIG_IGN, fflush of stdout or stderr (checkFixedFormCall)
      "fcntl", "signal", "fflush",
      // errno: a read or write of this thread's int (*__error()), only under
      // the deref the errno macro writes (checkFixedFormCall)
      "__error", "__errno_location",
      // std::error_code's categories; message() goes through strerror_r
      "generic_category", "system_category", "make_error_code",
      "make_error_condition",
      // what htons and friends expand to (Darwin, glibc)
      "__builtin_constant_p", "_OSSwapInt16", "_OSSwapInt32", "__bswap_16",
      "__bswap_32", "__builtin_bswap16", "__builtin_bswap32",
      "__uint16_identity", "__uint32_identity",
      // Not exit: it runs static destructors while other threads still run.
      // _Exit, like Rust's process::exit, runs no destructors.
      "_Exit",
      // exceptions
      "current_exception", "rethrow_exception", "uncaught_exceptions",
      // a borrow stored in the exception is refused (checkArgsRest)
      "make_exception_ptr", "throw_with_nested", "rethrow_if_nested",
      // what assert expands to
      "__builtin_expect", "__assert_rtn", "__assert_fail", "__assert",
      // read a compile-time flag only
      "is_constant_evaluated", "__builtin_is_constant_evaluated",
      // streams
      "back_inserter", "front_inserter", "inserter", "endl", "flush",
      "setprecision", "setw", "setfill", "boolalpha", "fixed", "hex", "dec"};
  return Names.contains(N);
}

// A listed C library function, whose pointer arguments and results have rules
// of their own (getenv only as a condition, errno's __error only under *).
static bool isListedCFunction(const FunctionDecl *FD) {
  return FD->isExternC() && FD->getIdentifier() &&
         isAllowedLibraryFunctionName(FD->getName());
}

// C functions a C++ header may declare at global scope without C linkage:
// libc++'s <math.h> and <stdlib.h> overloads (::abs(long), ::sqrt(float)) and
// the inline byte swaps htons expands to.
static bool isCNumericOverloadName(StringRef N) {
  // clang-format off
  static const llvm::StringSet<> Names = {
      "abs", "labs", "llabs", "fabs", "sqrt", "cbrt", "pow", "exp", "exp2",
      "log", "log2", "log10", "sin", "cos", "tan", "asin", "acos", "atan",
      "atan2", "sinh", "cosh", "tanh", "hypot", "floor", "ceil", "round",
      "lround", "llround", "trunc", "fmod", "remainder", "fmin", "fmax",
      "copysign", "nextafter", "nexttoward", "fma", "ldexp", "isnan", "isinf",
      "isfinite", "signbit", "isalpha", "isdigit", "isalnum", "isspace",
      "isupper", "islower", "isxdigit", "ispunct", "isprint", "iscntrl",
      "toupper", "tolower", "_OSSwapInt16", "_OSSwapInt32", "__bswap_16",
      "__bswap_32", "__uint16_identity", "__uint32_identity"};
  // clang-format on
  return Names.contains(N) && isAllowedLibraryFunctionName(N);
}

namespace {
class BanVisitor : public RecursiveASTVisitor<BanVisitor> {
  Sema &S;
  ASTContext &Ctx;

public:
  // The initializer of a static const table, whose borrows are checked on its
  // constant value instead (isStaticConstTableVar), so braced lists may build
  // view classes and aggregates of borrows.
  bool StaticTableInit = false;

private:
  llvm::SmallPtrSet<const LambdaExpr *, 4> AllowedLambdas;
  // Lambdas passed straight to a standard algorithm (not a wait predicate):
  // they may change what they capture by reference; the lifetime analysis
  // checks those places against the call's other arguments.
  llvm::SmallPtrSet<const LambdaExpr *, 4> AlgorithmLambdas;
  // A std class given a comparator that writes through two parameters
  // (WritableComparatorType), reported once per type.
  llvm::SmallPtrSet<const Type *, 4> AliasUnsafeTypesSeen;

  // Every way such a type comes to exist is checked, not only a variable
  // of it: a temporary, a deduced type, a name handed to make_unique. The
  // comparator's own body takes its parameters to be apart, which holds only
  // if no std class may call it with one object twice.
  // A std function template given a callable: the callable is one of its
  // template arguments, however it was spelled or deduced.
  void checkRule6Call(const CallExpr *CE) {
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD || !isInStd(FD) || S.getSourceManager().isInSystemHeader(
                                   CE->getBeginLoc()))
      return;
    const TemplateArgumentList *TA = FD->getTemplateSpecializationArgs();
    if (!TA)
      return;
    llvm::SmallVector<const Expr *, 4> Args(CE->arguments());
    // A generic parameter gets an element of one of the ranges. With ranges
    // of different element types, which one it gets is not known, so it is
    // judged as able to write (no element type).
    QualType Elem;
    for (const Expr *A : Args) {
      // A container named only by reference is not instantiated yet, and
      // its value_type cannot be read until it is.
      QualType AT = A->getType().getNonReferenceType();
      if (AT->getAsCXXRecordDecl() && !AT->isDependentType())
        (void)S.isCompleteType(CE->getBeginLoc(), AT);
      if (QualType E = libraryElementType({A}); !E.isNull()) {
        if (Elem.isNull())
          Elem = E;
        else if (E != Elem) {
          Elem = QualType();
          break;
        }
      }
    }
    for (const TemplateArgument &A : TA->asArray())
      if (A.getKind() == TemplateArgument::Type &&
          rule6::aliasUnsafe(A.getAsType(), Elem)) {
        if (!AliasUnsafeCallsSeen.insert(CE).second)
          return;
        // Handed as an argument: name the algorithm and the callable.
        QualType Want = A.getAsType().getCanonicalType().getUnqualifiedType();
        for (const Expr *Arg : Args) {
          QualType AT = Arg->getType().getNonReferenceType()
                            .getCanonicalType().getUnqualifiedType();
          if (AT->isFunctionType())
            AT = S.Context.getPointerType(AT);
          if (AT != Want)
            continue;
          const FunctionDecl *Callee = calledFunction(Arg);
          if (!Callee)
            if (const auto *RD = AT->getAsCXXRecordDecl()) {
              llvm::SmallVector<rule6::Target, 4> Targets;
              lifetimes::safeCXXCallTargets(RD, Targets);
              for (const rule6::Target &Tg : Targets)
                if (rule6::targetAliasUnsafe(Tg, Elem)) {
                  const auto *MD = dyn_cast_or_null<CXXMethodDecl>(Tg.Decl);
                  if (MD && MD->getOverloadedOperator() == OO_Call)
                    Callee = MD;
                  break;
                }
            }
          refuseWritableCallback(S, Arg, FD, Callee);
          return;
        }
        refuse(S, CE->getBeginLoc(), Rule::WritableComparatorType,
               {A.getAsType().getAsString()});
        return;
      }
  }
  llvm::SmallPtrSet<const CallExpr *, 4> AliasUnsafeCallsSeen;

  void checkAliasUnsafeType(QualType T, SourceLocation Loc,
                            const std::string &Name) {
    if (Loc.isInvalid() || S.getSourceManager().isInSystemHeader(Loc) ||
        !hasAliasUnsafeCallableArg(T))
      return;
    const Type *Key =
        T.getNonReferenceType().getCanonicalType().getUnqualifiedType()
            .getTypePtr();
    if (AliasUnsafeTypesSeen.insert(Key).second)
      refuse(S, Loc, Rule::WritableComparatorType, {Name});
  }
  // A condition variable wait's predicate. Waits stand only at the start of
  // a monitor method, where no borrow exists yet, so it may change this.
  llvm::SmallPtrSet<const LambdaExpr *, 4> CVPredicates;
  // auto f = [&x] { ... }; f();  A local lambda that captures by reference
  // and is only ever called, or handed by name to a standard algorithm or a
  // [[clang::noescape]] parameter (which only call it before returning). The borrow checker treats it like a view class:
  // it holds a borrow of each capture, and a call writes through them, so
  // the call ends borrows into what it captured and its arguments may not
  // overlap them. Captures it cannot follow that way are refused: this,
  // references, views and iterators (it tracks one level of borrow).
  llvm::SmallPtrSet<const LambdaExpr *, 4> NamedLambdas;
  bool isNamedLambda(const VarDecl *VD) {
    if (!VD->isLocalVarDecl() || VD->isStaticLocal() || !VD->getInit() ||
        VD->getType()->isReferenceType())
      return false;
    const auto *LE = dyn_cast<LambdaExpr>(VD->getInit()->IgnoreImplicit());
    if (!LE)
      return false;
    if (NamedLambdas.contains(LE))
      return true;
    bool ByRef = false;
    for (const LambdaCapture &C : LE->captures()) {
      // Read-only borrows that outlive any local: this in a const method,
      // and a const reference parameter (the caller's overlap check keeps
      // its referent alive for the whole call). The lambda cannot write
      // through them.
      if (C.getCaptureKind() == LCK_This) {
        if (!isInConstMethod(LE))
          return false;
        ByRef = true;
        continue;
      }
      if (!C.capturesVariable())
        return false;
      const auto *CV = dyn_cast<VarDecl>(C.getCapturedVar());
      if (CV && isa<ParmVarDecl>(CV) && CV->getType()->isReferenceType() &&
          CV->getType().getNonReferenceType().isConstQualified() &&
          !containsBorrow(CV->getType().getNonReferenceType())) {
        ByRef = true;
        continue;
      }
      if (!CV || CV->isInitCapture() || CV->getType()->isReferenceType() ||
          containsBorrow(CV->getType()))
        return false;
      ByRef |= C.getCaptureKind() == LCK_ByRef;
    }
    const auto *FD = dyn_cast<FunctionDecl>(VD->getDeclContext());
    if (!ByRef || !FD || !FD->getBody())
      return false;
    struct V : RecursiveASTVisitor<V> {
      const VarDecl *VD;
      unsigned Uses = 0, Calls = 0;
      bool Captured = false;
      // A call inside another lambda runs whenever that lambda does, out of
      // sight of the borrows around it.
      bool VisitLambdaExpr(LambdaExpr *E) {
        for (const LambdaCapture &C : E->captures())
          Captured |= C.capturesVariable() && C.getCapturedVar() == VD;
        return true;
      }
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        Uses += E->getDecl() == VD;
        return true;
      }
      bool VisitCallExpr(CallExpr *E) {
        if (auto OC = lifetimes::getSafeCXXCall(E); OC && OC->Op == OO_Call)
          if (const auto *D =
                  dyn_cast<DeclRefExpr>(OC->Object->IgnoreParenImpCasts()))
            Calls += D->getDecl() == VD;
        const auto *FD = E->getDirectCallee();
        if (!FD)
          return true;
        unsigned Shift = isa<CXXOperatorCallExpr>(E) && isa<CXXMethodDecl>(FD);
        for (unsigned I = Shift; I < E->getNumArgs(); ++I) {
          const Expr *A = E->getArg(I)->IgnoreImplicit();
          // Passed by value: the copy constructor reads the variable.
          if (const auto *CE = dyn_cast<CXXConstructExpr>(A);
              CE && CE->getNumArgs() == 1 &&
              CE->getConstructor()->isCopyOrMoveConstructor())
            A = CE->getArg(0)->IgnoreImplicit();
          const auto *D = dyn_cast<DeclRefExpr>(A);
          if (!D || D->getDecl() != VD)
            continue;
          const ParmVarDecl *P = I - Shift < FD->getNumParams()
                                     ? FD->getParamDecl(I - Shift)
                                     : nullptr;
          Calls += callsArgumentSynchronously(FD) ||
                   (P && P->hasAttr<NoEscapeAttr>());
        }
        return true;
      }
    } Vis;
    Vis.VD = VD;
    Vis.TraverseStmt(const_cast<Stmt *>(FD->getBody()));
    if (Vis.Captured || Vis.Uses != Vis.Calls)
      return false;
    NamedLambdas.insert(LE);
    return true;
  }

public:
  BanVisitor(Sema &S) : S(S), Ctx(S.getASTContext()) {}
  ~BanVisitor() {
    CStringUses.clear();
    ArgvIterVars.clear();
    ArgvSpanVars.clear();
  }

  // A lambda body is its own function and is checked as one.
  bool TraverseLambdaExpr(LambdaExpr *LE) {
    WalkUpFromLambdaExpr(LE);
    for (Expr *Init : LE->capture_inits())
      if (Init)
        TraverseStmt(Init);
    return true;
  }

  bool TraverseAttributedStmt(AttributedStmt *AS) {
    for (const Attr *A : AS->getAttrs())
      if (isSuppressed(A))
        return true;
    return RecursiveASTVisitor::TraverseAttributedStmt(AS);
  }

  // An unevaluated operand runs nothing, so what it names is not checked
  // (std::declval<T&>().x in decltype, sizeof or noexcept). A lambda in one
  // is still checked as its own function. sizeof of a variably modified type
  // evaluates its operand.
  bool TraverseUnaryExprOrTypeTraitExpr(UnaryExprOrTypeTraitExpr *E) {
    if (E->getTypeOfArgument()->isVariablyModifiedType())
      return RecursiveASTVisitor::TraverseUnaryExprOrTypeTraitExpr(E);
    return WalkUpFromUnaryExprOrTypeTraitExpr(E);
  }
  bool TraverseCXXNoexceptExpr(CXXNoexceptExpr *E) {
    return WalkUpFromCXXNoexceptExpr(E);
  }
  bool TraverseDecltypeTypeLoc(DecltypeTypeLoc, bool) { return true; }
  bool TraverseTypeOfExprTypeLoc(TypeOfExprTypeLoc, bool) { return true; }
  bool TraverseConceptSpecializationExpr(ConceptSpecializationExpr *E) {
    return WalkUpFromConceptSpecializationExpr(E);
  }
  bool TraverseRequiresExpr(RequiresExpr *E) {
    return WalkUpFromRequiresExpr(E);
  }

  bool VisitStmt(Stmt *St) {
    auto [Status, Fix] = kindStatus(St->getStmtClass());
    switch (Status) {
    case KindStatus::Modeled:
    case KindStatus::Merge:
    case KindStatus::Irrelevant:
    case KindStatus::RefusedOwn:
      return true;
    case KindStatus::RefusedIfBorrow: {
      // A glvalue names an object, so it borrows it as a reference would.
      const auto *E = dyn_cast<Expr>(St);
      if (E && (E->isTypeDependent() ||
                (!E->isGLValue() && !containsBorrow(E->getType()))))
        return true;
      break;
    }
    case KindStatus::Refused:
    case KindStatus::NotCxx:
      break;
    }
    S.Diag(St->getBeginLoc(), diag::err_safe_cxx_unchecked_kind)
        << isa<Expr>(St) << St->getStmtClassName()
        << (Fix.empty() ? "move it into an unchecked function" : Fix)
        << safeCXXCode(Rule::KindNotChecked);
    return true;
  }
  bool VisitCastExpr(CastExpr *E) {
    if (SigIgnCasts.contains(E))
      return true;
    if (!isAllowedCast(E->getCastKind()))
      ban(S, Rule::KindNotChecked, E->getBeginLoc(),
          ("the " + std::string(E->getCastKindName()) + " conversion").c_str(),
          "Safe C++ accepts only the conversions it can check");
    return true;
  }

  // std::cin reads are allowed where they touch none of the stream's shared
  // settings: the standard promises that a synchronized standard stream's
  // input functions do not race ([iostream.objects.overview]), but width,
  // flags, locale and tie are plain fields every thread sees. So: >> into a
  // number, std::getline, and const members (operator bool, eof). Not >> into
  // a std::string, which resets width (TSan reports it), and not
  // manipulators, which change flags. Pre-order traversal visits each call
  // before the std::cin inside it.
  llvm::SmallPtrSet<const Expr *, 4> StdinReads, StdinOther;
  static const DeclRefExpr *stdinRoot(const Expr *E) {
    E = E->IgnoreParenImpCasts();
    if (auto Op = lifetimes::getSafeCXXCall(E);
        Op && Op->getOperator() == OO_GreaterGreater && Op->getNumArgs() == 2)
      return stdinRoot(Op->getArg(0));
    const auto *DRE = dyn_cast<DeclRefExpr>(E);
    const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    return VD && VD->hasGlobalStorage() && isInStd(VD) && VD->getIdentifier() &&
                   (VD->getName() == "cin" || VD->getName() == "wcin")
               ? DRE
               : nullptr;
  }
  void noteStdinUse(CallExpr *CE) {
    if (const auto *Op = dyn_cast<CXXOperatorCallExpr>(CE)) {
      const auto *MD = dyn_cast_or_null<CXXMethodDecl>(Op->getCalleeDecl());
      if (Op->getOperator() == OO_GreaterGreater && Op->getNumArgs() == 2) {
        if (const DeclRefExpr *R = stdinRoot(Op->getArg(0))) {
          QualType T = Op->getArg(1)->getType().getNonReferenceType();
          (T->isArithmeticType() ? StdinReads : StdinOther).insert(R);
        }
      } else if (MD && Op->getNumArgs() > 0) {
        if (const DeclRefExpr *R = stdinRoot(Op->getArg(0)))
          (MD->isConst() ? StdinReads : StdinOther).insert(R);
      }
      return;
    }
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(CE)) {
      if (const DeclRefExpr *R = stdinRoot(MC->getImplicitObjectArgument())) {
        const CXXMethodDecl *MD = MC->getMethodDecl();
        (MD && MD->isConst() ? StdinReads : StdinOther).insert(R);
      }
      return;
    }
    if (const FunctionDecl *FD = CE->getDirectCallee();
        FD && isInStd(FD) && FD->getIdentifier() &&
        FD->getName() == "getline" && CE->getNumArgs() >= 2)
      if (const DeclRefExpr *R = stdinRoot(CE->getArg(0)))
        StdinReads.insert(R);
  }

  // std::cout and friends are globals whose formatting state (width, reset
  // by every formatted write) every thread changes without a lock. stdio
  // locks its FILE.
  bool VisitDeclRefExpr(DeclRefExpr *E) {
    checkTrustedMember(E->getDecl(), E->getBeginLoc());
    if (const auto *VD = dyn_cast<VarDecl>(E->getDecl());
        VD && ArgvSpanVars.contains(VD))
      checkArgvSpanUse(E);
    if (isMainArgv(E) && !ArgvBases.count(E))
      refuse(S, E->getBeginLoc(), Rule::UsingMainSArgvArgvI);
    if (const auto *VD = dyn_cast<VarDecl>(E->getDecl());
        VD && VD->hasGlobalStorage() && isInStd(VD) && VD->getIdentifier()) {
      StringRef N = VD->getName();
      if (N == "cin" || N == "wcin") {
        if (!StdinReads.count(E) || StdinOther.count(E))
          refuse(S, E->getBeginLoc(), Rule::StdCinStdGetlineIntoNumber);
      } else if (N == "cout" || N == "cerr" || N == "clog" || N == "wcout" ||
                 N == "wcerr" || N == "wclog")
        refuse(S, E->getBeginLoc(), Rule::GlobalStandardStream);
    }
    // A variable with static storage in a library outside std is shared by
    // every thread with no lock, and a reference into it is tracked by
    // nothing (any function may resize it). Only constants; stdout and stderr
    // are FILE objects libc locks on every call.
    if (const auto *VD = dyn_cast<VarDecl>(E->getDecl()))
      checkLibraryVariable(VD, E->getBeginLoc(), E);
    return true;
  }

  void checkLibraryVariable(const VarDecl *VD, SourceLocation Loc,
                            const Expr *E) {
    if (!VD->hasGlobalStorage() || isInStd(VD) ||
        !S.getSourceManager().isInSystemHeader(
            S.getSourceManager().getExpansionLoc(VD->getLocation())) ||
        isStdStream(S, E))
      return;
    if (!isImmutableStatic(VD, /*AllowReference=*/false)) {
      refuse(S, Loc, Rule::LibraryVariableNotConstant);
      return;
    }
    // A constant may still lead to mutable state checked code cannot track.
    llvm::SmallPtrSet<const CXXRecordDecl *, 8> Seen;
    if (libraryGlobalHoldsBorrow(VD->getType(), Seen))
      ban(S, Rule::LibraryVariableNotConstant, Loc,
          ("library variable '" + VD->getName() +
           "', which holds a raw pointer, reference, view, iterator or "
           "std::function,")
              .str(),
          "nothing tracks what it points at, which any library function may "
          "change or free; take the object as a parameter instead");
  }

  bool VisitCXXNewExpr(CXXNewExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::New);
    return true;
  }
  bool VisitCXXDeleteExpr(CXXDeleteExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::Delete);
    return true;
  }
  bool VisitCXXReinterpretCastExpr(CXXReinterpretCastExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::ReinterpretCast);
    return true;
  }
  bool VisitCXXConstCastExpr(CXXConstCastExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::ConstCast);
    return true;
  }
  bool VisitCXXStaticCastExpr(CXXStaticCastExpr *E) {
    switch (E->getCastKind()) {
    case CK_BaseToDerived:
    case CK_BaseToDerivedMemberPointer:
      refuse(S, E->getBeginLoc(), Rule::StaticCastDownClassHierarchy);
      break;
    case CK_BitCast:
      refuse(S, E->getBeginLoc(), Rule::StaticCastVoid);
      break;
    default:
      break;
    }
    return true;
  }
  bool checkCStyleCast(ExplicitCastExpr *E) {
    if (SigIgnCasts.contains(E))
      return true;
    QualType T = E->getTypeAsWritten();
    if ((T->isPointerType() || T->isReferenceType() ||
         T->isMemberPointerType()) &&
        E->getCastKind() != CK_NullToPointer)
      refuse(S, E->getBeginLoc(), Rule::CStyleCastPointerReferenceType);
    return true;
  }
  bool VisitCStyleCastExpr(CStyleCastExpr *E) { return checkCStyleCast(E); }
  bool VisitCXXFunctionalCastExpr(CXXFunctionalCastExpr *E) {
    return checkCStyleCast(E);
  }

  bool VisitBinaryOperator(BinaryOperator *E) {
    if (E->isPtrMemOp())
      checkOwnerMemberPointer(E);
    if (E->getOpcode() == BO_Assign)
      checkViewFieldAssign(E->getLHS(), E->getOperatorLoc());
    switch (E->getOpcode()) {
    case BO_Add:
    case BO_Sub:
    case BO_AddAssign:
    case BO_SubAssign:
      if ((E->getLHS()->getType()->isPointerType() ||
           E->getRHS()->getType()->isPointerType()) &&
          !ArgvRanges.contains(E))
        refuse(S, E->getOperatorLoc(), Rule::PointerArithmetic);
      break;
    default:
      break;
    }
    return true;
  }
  bool VisitUnaryOperator(UnaryOperator *E) {
    if (E->isIncrementDecrementOp() &&
        E->getSubExpr()->getType()->isPointerType())
      refuse(S, E->getOperatorLoc(), Rule::PointerArithmetic);
    // A raw pointer to an object has no length and no lifetime the library
    // can see; Safe C++ code borrows with references instead.
    if (E->getOpcode() == UO_AddrOf && E->getType()->isPointerType() &&
        !PmrArenaAddrs.contains(E))
      refuse(S, E->getOperatorLoc(), Rule::TakingAddressObject);
    return true;
  }
  // argv[i] in main: checked against argc when it runs. argv itself is used
  // only that way (no copy, no reassignment), so the bound always fits it.
  // argv[i] is only read: a pointer stored there (argv[1] = s.data()) would
  // dangle while every later argv[i] is still trusted as a C string.
  llvm::SmallPtrSet<const Expr *, 4> ArgvBases;
  bool VisitArraySubscriptExpr(ArraySubscriptExpr *E) {
    if (isMainArgv(E->getBase())) {
      ArgvBases.insert(E->getBase()->IgnoreParenImpCasts());
      if (!ReadSubscripts.contains(E))
        refuse(S, E->getBeginLoc(), Rule::ChangingBindingReferenceArgvI);
      return true;
    }
    if (const ConstantArrayType *AT = constTable(E, S.Context)) {
      if (!constTableIndexFits(E, AT, S.Context))
        ban(S, Rule::IndexRawArray, E->getIdx()->getBeginLoc(), "a constant index outside the table",
            ("the table has " + std::to_string(AT->getZExtSize()) + " elements")
                .c_str());
      return true;
    }
    refuse(S, E->getBeginLoc(), Rule::IndexRawArray,
           {quoted(S, E, "this subscript")});
    return true;
  }
  // ---- main's arguments, the environment, files and sockets ----
  //
  // main's argv and argc as one range: std::span(argv, argc) and
  // std::vector<std::string>(argv, argv + argc). The standard gives argv argc
  // entries, each a C string that lives as long as the program, so the range
  // is exact as long as main never changes argc or argv (or argv[i], refused
  // above) and nothing can call main again (refused in VisitCallExpr).
  std::unique_ptr<ParentMap> PM;
  const ParentMap &parents() {
    if (!PM) {
      PM = std::make_unique<ParentMap>(const_cast<Stmt *>(Fn->getBody()));
      // A member initializer is outside the body.
      if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(Fn))
        for (const CXXCtorInitializer *I : Ctor->inits())
          if (I->getInit())
            PM->addStmt(I->getInit());
    }
    return *PM;
  }
  // Whether the lvalue E is only read or assigned right here: nothing that
  // could write it later is left behind.
  bool usedInPlace(const Expr *E) {
    if (usedOnlyAsConst(E))
      return true;
    if (!Fn || !Fn->getBody())
      return false;
    const ParentMap &P = parents();
    const Stmt *Cur = E, *Up = P.getParent(Cur);
    while (Up && (isa<ParenExpr>(Up) || isa<ExprWithCleanups>(Up))) {
      Cur = Up;
      Up = P.getParent(Cur);
    }
    if (!Up)
      return false;
    // The value of a statement is dropped.
    if (!isa<Expr>(Up))
      return !isa<DeclStmt, ReturnStmt, CoreturnStmt, CXXForRangeStmt,
                  AsmStmt>(Up);
    if (const auto *Cast = dyn_cast<ExplicitCastExpr>(Up))
      return Cast->getType()->isVoidType();
    // '*p = 1' and '++*p' are the number again: 'inc(++*p)' hands it out.
    if (const auto *BO = dyn_cast<BinaryOperator>(Up)) {
      if (BO->isAssignmentOp())
        return BO->getLHS() == Cur && usedInPlace(BO);
      return BO->isCommaOp() && (BO->getLHS() == Cur || usedInPlace(BO));
    }
    if (const auto *UO = dyn_cast<UnaryOperator>(Up))
      return UO->isPostfix() || (UO->isPrefix() && UO->isIncrementDecrementOp() &&
                                 usedInPlace(UO));
    if (const auto *CO = dyn_cast<AbstractConditionalOperator>(Up))
      return usedInPlace(CO);
    return false;
  }
  // Whether the lvalue E (*p on a const unique_ptr) is only used as a const
  // object, the way p->f() with f const is: a const method called on it or
  // a scalar field read, bound to a const reference (a variable, a
  // parameter, the result), or cast to one. Nothing can change an object
  // through a const lvalue in Safe C++ (no mutable, no const_cast), so the
  // deep const of the owner holds.
  bool usedOnlyAsConst(const Expr *E) {
    if (!Fn || !Fn->getBody())
      return false;
    const ParentMap &P = parents();
    const Stmt *Cur = E;
    const Stmt *Up = P.getParent(Cur);
    while (Up && (isa<ParenExpr>(Up) ||
                  (isa<ImplicitCastExpr>(Up) &&
                   cast<ImplicitCastExpr>(Up)->getCastKind() == CK_NoOp))) {
      Cur = Up;
      Up = P.getParent(Cur);
    }
    if (!Up)
      return false;
    auto IsConstRef = [](QualType T) {
      return T->isLValueReferenceType() &&
             T.getNonReferenceType().isConstQualified();
    };
    if (const auto *ICE = dyn_cast<ImplicitCastExpr>(Up))
      return ICE->getCastKind() == CK_LValueToRValue;
    if (const auto *ME = dyn_cast<MemberExpr>(Up)) {
      if (ME->getBase() != Cur || ME->isArrow())
        return false;
      if (const auto *MD = dyn_cast<CXXMethodDecl>(ME->getMemberDecl()))
        return MD->isConst();
      if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl()))
        return !F->getType()->isReferenceType() && usedOnlyAsConst(ME);
      return false;
    }
    if (const auto *DS = dyn_cast<DeclStmt>(Up)) {
      for (const Decl *D : DS->decls())
        if (const auto *VD = dyn_cast<VarDecl>(D);
            VD && VD->getInit() &&
            VD->getInit()->IgnoreParenImpCasts() ==
                cast<Expr>(Cur)->IgnoreParenImpCasts())
          return IsConstRef(VD->getType());
      return false;
    }
    if (isa<ReturnStmt>(Up))
      return IsConstRef(Fn->getReturnType());
    if (const auto *Cast = dyn_cast<ExplicitCastExpr>(Up))
      return (isa<CXXDynamicCastExpr>(Cast) || isa<CXXStaticCastExpr>(Cast)) &&
             IsConstRef(Cast->getTypeAsWritten());
    auto ConstParam = [&](const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                          unsigned Shift) {
      for (unsigned I = 0; I < Args.size(); ++I)
        if (Args[I] == Cur)
          return FD && I >= Shift && I - Shift < FD->getNumParams() &&
                 IsConstRef(FD->getParamDecl(I - Shift)->getType());
      return false;
    };
    if (const auto *CE = dyn_cast<CXXConstructExpr>(Up))
      return ConstParam(CE->getConstructor(),
                        ArrayRef(CE->getArgs(), CE->getNumArgs()), 0);
    if (const auto *CE = dyn_cast<CallExpr>(Up)) {
      const FunctionDecl *FD = CE->getDirectCallee();
      unsigned Shift = isa<CXXOperatorCallExpr>(CE) &&
                               isa_and_nonnull<CXXMethodDecl>(FD) &&
                               cast<CXXMethodDecl>(FD)->isInstance()
                           ? 1
                           : 0;
      // The object of an operator method: const if the method is.
      if (Shift && CE->getArg(0) == Cur)
        return cast<CXXMethodDecl>(FD)->isConst();
      return ConstParam(FD, ArrayRef(CE->getArgs(), CE->getNumArgs()), Shift);
    }
    return false;
  }

  llvm::SmallVector<const DeclRefExpr *, 8> usesOf(const VarDecl *VD,
                                                   const Stmt *Root) {
    struct V : RecursiveASTVisitor<V> {
      const VarDecl *VD;
      llvm::SmallVector<const DeclRefExpr *, 8> Uses;
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        if (E->getDecl() == VD)
          Uses.push_back(E);
        return true;
      }
    } Vis;
    Vis.VD = VD;
    if (Root)
      Vis.TraverseStmt(const_cast<Stmt *>(Root));
    return Vis.Uses;
  }
  std::optional<bool> MainArgsRead;
  bool mainArgsOnlyRead() {
    if (!MainArgsRead) {
      MainArgsRead = Fn && Fn->isMain() && Fn->getBody() &&
                     Fn->getNumParams() >= 2;
      for (unsigned I = 0; I < 2 && *MainArgsRead; ++I)
        for (const DeclRefExpr *E : usesOf(Fn->getParamDecl(I), Fn->getBody()))
          if (!onlyReads(S, parents(), E))
            MainArgsRead = false;
    }
    return *MainArgsRead;
  }
  static const CXXConstructExpr *argvSpanCtor(const Expr *E) {
    E = E->IgnoreImplicit();
    if (const auto *FC = dyn_cast<CXXFunctionalCastExpr>(E))
      E = FC->getSubExpr()->IgnoreImplicit();
    const auto *CE = dyn_cast<CXXConstructExpr>(E);
    if (!CE)
      return nullptr;
    if (CE->getNumArgs() == 1 &&
        CE->getConstructor()->isCopyOrMoveConstructor())
      return argvSpanCtor(CE->getArg(0));
    if (CE->getNumArgs() == 2 && stdRecordName(CE->getType()) == "span" &&
        lifetimes::isMainArgvExpr(CE->getArg(0)) &&
        lifetimes::isMainArgcExpr(CE->getArg(1)))
      return CE;
    return nullptr;
  }
  static bool isArgvVectorCtor(const CXXConstructExpr *CE) {
    if (CE->getNumArgs() != 2 || stdRecordName(CE->getType()) != "vector" ||
        !lifetimes::isMainArgvRange(CE->getArg(0), CE->getArg(1)))
      return false;
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        CE->getType()->getAsCXXRecordDecl());
    if (!CTSD || CTSD->getTemplateArgs().size() == 0 ||
        CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return false;
    StringRef N = stdRecordName(CTSD->getTemplateArgs()[0].getAsType());
    return N == "basic_string" || N == "basic_string_view";
  }
  // The argv range constructors, whose arguments are not checked further,
  // and the 'argv + argc' each vector one ends with.
  llvm::SmallPtrSet<const Expr *, 4> ArgvRanges;
  bool checkArgvRange(const CXXConstructExpr *CE) {
    if (argvSpanCtor(CE) != CE && !isArgvVectorCtor(CE))
      return false;
    if (!mainArgsOnlyRead())
      refuse(S, CE->getBeginLoc(), Rule::RangeOverMainSArgvMain);
    ArgvRanges.insert(CE);
    for (const Expr *A : CE->arguments()) {
      const Expr *E = A->IgnoreParenImpCasts();
      if (const auto *Add = dyn_cast<BinaryOperator>(E)) {
        ArgvRanges.insert(Add);
        E = (lifetimes::isMainArgvExpr(Add->getLHS()) ? Add->getLHS()
                                                      : Add->getRHS())
                ->IgnoreParenImpCasts();
      }
      ArgvBases.insert(E);
    }
    return true;
  }
  // A local span of argv: its elements are argv[i]. It is only indexed and
  // read (a[i]), asked its size, or ranged over, since a write through it
  // (a[0] = s.data()) would leave a dangling pointer in argv.
  llvm::SmallPtrSet<const Expr *, 4> ArgvSpanRanges;
  void checkArgvSpanUse(const DeclRefExpr *E) {
    if (ArgvSpanRanges.contains(E))
      return;
    const ParentMap &P = parents();
    const Stmt *Cur = E, *Up = P.getParent(Cur);
    while (Up && (isa<ParenExpr>(Up) ||
                  (isa<ImplicitCastExpr>(Up) &&
                   cast<ImplicitCastExpr>(Up)->getCastKind() == CK_NoOp))) {
      Cur = Up;
      Up = P.getParent(Cur);
    }
    if (const auto *OC = dyn_cast_or_null<CXXOperatorCallExpr>(Up);
        OC && OC->getOperator() == OO_Subscript && OC->getArg(0) == Cur &&
        ReadSubscripts.contains(OC))
      return;
    if (const auto *ME = dyn_cast_or_null<MemberExpr>(Up))
      if (const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(P.getParent(ME));
          MC && MC->getMethodDecl() && MC->getMethodDecl()->getIdentifier() &&
          llvm::is_contained({StringRef("size"), StringRef("empty")},
                             MC->getMethodDecl()->getName()))
        return;
    refuse(S, E->getBeginLoc(), Rule::UsingSpanMainSArgvReading);
  }
  // for (std::string_view s : std::span(argv, argc)): each *it is argv[i],
  // and a pointer loop variable holds it for the whole body.
  void noteArgvRangeFor(const CXXForRangeStmt *St) {
    const Expr *RI = St->getRangeInit();
    if (!RI)
      return;
    const auto *DRE = dyn_cast<DeclRefExpr>(RI->IgnoreParenImpCasts());
    const auto *RV = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    if (RV && ArgvSpanVars.contains(RV))
      ArgvSpanRanges.insert(DRE);
    else if (!argvSpanCtor(RI))
      return;
    const VarDecl *LV = St->getLoopVariable();
    QualType T = LV->getType();
    if (T->isReferenceType() && !T.getNonReferenceType().isConstQualified()) {
      refuse(S, LV->getLocation(), Rule::NonConstReferenceElementMainS);
      return;
    }
    if (const auto *BS = dyn_cast_or_null<DeclStmt>(St->getBeginStmt()))
      if (const auto *B = dyn_cast_or_null<VarDecl>(BS->getSingleDecl()))
        ArgvIterVars.insert(B);
    if (T.getNonReferenceType()->isPointerType())
      markCStringUses(LV, St->getBody(), nullptr);
  }
  // A pointer local that holds a C string within Scope: every use of it only
  // reads it and lies in Scope (or in Cond, the if's own test). Its uses in
  // Scope then count as C strings.
  bool markCStringUses(const VarDecl *VD, const Stmt *Scope, const Expr *Cond) {
    if (!Fn || !Fn->getBody() || !Scope)
      return false;
    llvm::SmallVector<const DeclRefExpr *, 8> In = usesOf(VD, Scope),
                                              Test = usesOf(VD, Cond);
    for (const DeclRefExpr *E : usesOf(VD, Fn->getBody()))
      if (!onlyReads(S, parents(), E) ||
          (!llvm::is_contained(In, E) && !llvm::is_contained(Test, E)))
        return false;
    CStringUses.insert(In.begin(), In.end());
    return true;
  }
  // if (const char *v = std::getenv("HOME")) { std::string s = v; }: v is not
  // null in the first branch, and the string lives until the environment
  // changes, which setenv, putenv and unsetenv do and Safe C++ refuses.
  // Anywhere else the result may be null.
  llvm::SmallPtrSet<const Expr *, 2> GetenvConds;
  static bool isGetenv(const FunctionDecl *FD) {
    return FD && FD->getIdentifier() && FD->getName() == "getenv" &&
           !isa<CXXMethodDecl>(FD);
  }
  void noteGetenvIf(const IfStmt *St) {
    const VarDecl *CV = St->getConditionVariable();
    if (!CV || !CV->getInit() || !CV->getType()->isPointerType())
      return;
    const auto *CE = dyn_cast<CallExpr>(CV->getInit()->IgnoreParenImpCasts());
    if (CE && isGetenv(CE->getDirectCallee()) &&
        markCStringUses(CV, St->getThen(), St->getCond()))
      GetenvConds.insert(CE);
  }

  // A pointer and a length a std stream method trusts, written as the data()
  // and size() of one buffer variable: in.read(s.data(), s.size()). The other
  // arguments have no side effects and do not name the buffer, so it is
  // unchanged between the two calls and the method's write or read stays
  // inside it. Elements are bytes, so size() is the length in bytes. POSIX
  // calls (recv, send, ...) get no such form: safe-cxx-std wraps them.
  llvm::SmallPtrSet<const Expr *, 4> SizedBufferData;
  static const VarDecl *bufferCallVar(const Expr *E, StringRef Method) {
    const auto *MC = dyn_cast<CXXMemberCallExpr>(E->IgnoreParenImpCasts());
    const CXXMethodDecl *MD = MC ? MC->getMethodDecl() : nullptr;
    if (!MD || !MD->getIdentifier() || MD->getName() != Method ||
        MC->getNumArgs() != 0)
      return nullptr;
    StringRef R = stdRecordName(MD->getParent());
    if (R != "basic_string" && R != "basic_string_view" && R != "vector" &&
        R != "array" && R != "span")
      return nullptr;
    const auto *DRE = dyn_cast<DeclRefExpr>(
        MC->getImplicitObjectArgument()->IgnoreParenImpCasts());
    return DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
  }
  bool isSizedBufferArg(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                        unsigned I, unsigned Shift) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (!MD || !FD->getIdentifier() || I < Shift || I + 1 >= Args.size() ||
        I + 1 - Shift >= FD->getNumParams() ||
        !FD->getParamDecl(I + 1 - Shift)->getType()->isIntegerType() ||
        !stdRecordName(MD->getParent()).contains("stream") ||
        !llvm::is_contained({StringRef("read"), StringRef("readsome"),
                             StringRef("write"), StringRef("get"),
                             StringRef("getline")},
                            FD->getName()))
      return false;
    const VarDecl *Buf = bufferCallVar(Args[I], "data");
    if (!Buf || bufferCallVar(Args[I + 1], "size") != Buf)
      return false;
    QualType Elt =
        Args[I]->IgnoreParenImpCasts()->getType()->getPointeeType();
    bool Byte = (Elt->isAnyCharacterType() &&
                 S.Context.getTypeSize(Elt) == S.Context.getCharWidth()) ||
                (Elt->isEnumeralType() && stdRecordName(Elt).empty() &&
                 Elt->getAsTagDecl()->getIdentifier() &&
                 Elt->getAsTagDecl()->getName() == "byte" &&
                 isInStd(Elt->getAsTagDecl()));
    if (!Byte)
      return false;
    for (unsigned J = 0; J < Args.size(); ++J)
      if (J != I && J != I + 1 &&
          (Args[J]->HasSideEffects(S.Context) || !usesOf(Buf, Args[J]).empty()))
        return false;
    SizedBufferData.insert(Args[I]->IgnoreParenImpCasts());
    return true;
  }

  // The safe-cxx-std function (and its header) that does what a POSIX call
  // does with a pointer argument, for the error that refuses the pointer.
  static std::optional<std::pair<StringRef, StringRef>>
  posixReplacement(const FunctionDecl *FD) {
    if (!FD->getIdentifier() || isa<CXXMethodDecl>(FD) ||
        !FD->getDeclContext()->getRedeclContext()->isTranslationUnit())
      return std::nullopt;
    return llvm::StringSwitch<std::optional<std::pair<StringRef, StringRef>>>(
               FD->getName())
        .Case("send", {{"safe::send", "safe/fd.hpp"}})
        .Case("recv", {{"safe::recv", "safe/fd.hpp"}})
        .Case("read", {{"safe::read", "safe/fd.hpp"}})
        .Case("write", {{"safe::write", "safe/fd.hpp"}})
        .Case("poll", {{"safe::poll with safe::pollfd_entry", "safe/fd.hpp"}})
        .Case("bind", {{"safe::bind with a safe::address", "safe/fd.hpp"}})
        .Case("connect",
              {{"safe::connect with a safe::address", "safe/fd.hpp"}})
        .Case("accept", {{"safe::accept", "safe/fd.hpp"}})
        .Case("setsockopt",
              {{"safe::set_reuse_address or safe::set_timeout", "safe/fd.hpp"}})
        .Case("getsockopt", {{"safe::socket_error (SO_ERROR)", "safe/fd.hpp"}})
        .Case("getpeername", {{"safe::peer_address", "safe/fd.hpp"}})
        .Case("getsockname", {{"safe::local_address", "safe/fd.hpp"}})
        .Case("inet_pton", {{"safe::address::parse", "safe/address.hpp"}})
        .Case("inet_ntop", {{"safe::address::to_string", "safe/address.hpp"}})
        .Default(std::nullopt);
  }

  // C library calls Safe C++ takes in one fixed form only.
  llvm::SmallPtrSet<const Expr *, 2> SigIgnCasts;
  // &arena handed to a std::pmr container or arena (checkPmrResourceArg).
  llvm::SmallPtrSet<const Expr *, 4> PmrArenaAddrs;
  static bool isMacroArg(const Expr *E, StringRef Macro, const Sema &S) {
    SourceLocation L = E->getBeginLoc();
    return L.isMacroID() &&
           Lexer::getImmediateMacroName(L, S.getSourceManager(),
                                        S.getLangOpts()) == Macro;
  }
  void checkFixedFormCall(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                          SourceLocation Loc) {
    if (!FD->getIdentifier() || isa<CXXMethodDecl>(FD) ||
        !FD->getDeclContext()->getRedeclContext()->isTranslationUnit() ||
        !isTrusted(S, FD->getLocation()))
      return;
    StringRef N = FD->getName();
    auto Const = [&](const Expr *E) {
      return E->getIntegerConstantExpr(S.Context);
    };
    // The int forms only: F_GETFL (3) and F_SETFL (4) on Linux, Darwin and
    // the BSDs. Other commands take pointers (F_GETLK) or change what a
    // descriptor number means (F_DUPFD).
    if (N == "fcntl") {
      std::optional<llvm::APSInt> Cmd =
          Args.size() >= 2 ? Const(Args[1]) : std::nullopt;
      bool Ok =
          Cmd && ((*Cmd == 3 && Args.size() == 2) ||
                  (*Cmd == 4 && Args.size() == 3 &&
                   Args[2]->IgnoreParenImpCasts()->getType()->isIntegerType()));
      if (!Ok)
        refuse(S, Loc, Rule::FcntlFcntlFdFGETFLFcntlFd);
    }
    // signal(SIGPIPE, SIG_IGN) installs no handler; a handler would run in
    // the middle of any code of this thread. SIGPIPE is 13 on Linux, Darwin
    // and the BSDs. The old handler it returns is dropped, never called.
    if (N == "signal") {
      std::optional<llvm::APSInt> Sig =
          Args.size() == 2 ? Const(Args[0]) : std::nullopt;
      const Stmt *Up = Fn && Fn->getBody() && CurCall
                           ? parents().getParentIgnoreParenImpCasts(
                                 const_cast<Expr *>(CurCall))
                           : nullptr;
      if (isa_and_nonnull<ExprWithCleanups>(Up))
        Up = parents().getParentIgnoreParenImpCasts(const_cast<Stmt *>(Up));
      if (!Sig || *Sig != 13 || !isMacroArg(Args[1], "SIG_IGN", S) ||
          !isa_and_nonnull<CompoundStmt>(Up)) {
        refuse(S, Loc, Rule::SignalStatementSignalSIGPIPESIGIGN);
      } else {
        // The casts inside SIG_IGN's expansion: (void (*)(int))1.
        for (const Expr *E = Args[1]; E;) {
          if (const auto *CE = dyn_cast<CastExpr>(E)) {
            SigIgnCasts.insert(CE);
            E = CE->getSubExpr();
          } else if (const auto *PE = dyn_cast<ParenExpr>(E)) {
            E = PE->getSubExpr();
          } else {
            E = nullptr;
          }
        }
      }
    }
    // A descriptor is a number anyone may copy: closing one copy leaves the
    // others naming whatever open() or accept() reuses the number for next.
    // safe::unique_fd owns it and closes it once.
    if (N == "close")
      refuse(S, Loc, Rule::CloseRawDescriptor);
    if (N == "fflush" && !(Args.size() == 1 && isStdStream(S, Args[0])))
      refuse(S, Loc, Rule::FflushFflushStdoutFflushStderr);
    // errno is (*__error()) on Darwin and (*__errno_location()) on glibc: the
    // pointer is only ever dereferenced, never kept.
    if (N == "__error" || N == "__errno_location") {
      const auto *U = Fn && Fn->getBody() && CurCall
                          ? dyn_cast_or_null<UnaryOperator>(
                                parents().getParentIgnoreParenImpCasts(
                                    const_cast<Expr *>(CurCall)))
                          : nullptr;
      if (!U || U->getOpcode() != UO_Deref)
        ban(S, Rule::NotOnLibraryList, Loc, ("'" + N + "' other than through errno").str().c_str(),
            "read or set errno");
    }
  }

  // Two handlers can name one thrown object (throw; caught again), so a
  // handler may not change it: views into it then last as long as the
  // handler.
  bool VisitCXXCatchStmt(CXXCatchStmt *C) {
    if (const VarDecl *VD = C->getExceptionDecl();
        VD && VD->getType()->isReferenceType() &&
        !VD->getType().getNonReferenceType().isConstQualified())
      refuse(S, VD->getLocation(), Rule::CatchingNonConstReference);
    return true;
  }

  // A view class is built by its constructor, which says what it borrows.
  // The constructors a braced list makes ({"ab", 100} as a std::string) are
  // in its semantic form, which the traversal does not visit.
  llvm::DenseSet<const CXXConstructExpr *> SeenConstructs;
  void checkListConstructors(Expr *X) {
    if (!X || isa<LambdaExpr>(X))
      return;
    if (auto *CE = dyn_cast<CXXConstructExpr>(X))
      VisitCXXConstructExpr(CE);
    for (Stmt *C : X->children())
      if (auto *CX = dyn_cast_or_null<Expr>(C))
        checkListConstructors(CX);
    if (auto *IL = dyn_cast<InitListExpr>(X))
      checkListConstructors(IL->getArrayFiller());
  }

  // A multi-borrow value is built by a checked step (a braced list, a
  // library call) or returned by a function whose body the checker sees and
  // holds to the same checks. One returned by a call it cannot follow (a
  // declaration only, a function pointer) is refused.
  void checkUnseenMultiBorrow(const CallExpr *CE) {
    if (!holdsSeveralWritableOwningViews(CE->getType()) || CE->isGLValue())
      return;
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD ||
        (!isInStd(FD) && !FD->hasBody() && !FD->isTemplateInstantiation()))
      banOverlappingWritableViews(S, CE->getBeginLoc());
  }

  void refuseOverrides(InitListExpr *Sem) {
    for (Expr *Init : Sem->inits()) {
      if (!Init)
        continue;
      if (auto *U = dyn_cast<DesignatedInitUpdateExpr>(Init))
        VisitStmt(U);
      else if (auto *L = dyn_cast<InitListExpr>(Init); L && L->isSemanticForm())
        refuseOverrides(L);
    }
  }
  bool VisitInitListExpr(InitListExpr *E) {
    if (InitListExpr *Sem = E->isSemanticForm() ? E : E->getSemanticForm();
        Sem && !Sem->isSyntacticForm())
      checkListConstructors(Sem);
    if (InitListExpr *Sem = E->isSemanticForm() ? E : E->getSemanticForm()) {
      checkPmrFieldInits(Sem->getType(), Sem->inits());
      // The walk sees only the written list. A designator that overrides part
      // of an earlier initializer ({.p = f(), .p.a = 1}) exists only in the
      // semantic form, so the kind table's refusal is applied here.
      if (E->isSyntacticForm() || !E->getSyntacticForm())
        refuseOverrides(Sem);
    }
    if (const auto *RD = E->getType()->getAsCXXRecordDecl();
        RD && (lifetimes::isSafeCXXViewClass(RD) || isTrustedClass(RD))) {
      if (!StaticTableInit) {
        refuse(S, E->getBeginLoc(), Rule::BuildingViewClassWithoutConstructor);
        noteInferredViewClass(S, RD);
      }
    }
    // std::array<string_view, 2>{...}: the analysis does not carry the
    // elements' borrows into an aggregate built from a list.
    else if (!StaticTableInit)
      checkBorrowTemporary(E);
    return true;
  }
  // V v(t): aggregate initialization with parentheses, same as with braces.
  bool VisitCXXParenListInitExpr(CXXParenListInitExpr *E) {
    checkPmrFieldInits(E->getType(), E->getInitExprs());
    if (const auto *RD = E->getType()->getAsCXXRecordDecl();
        RD && (lifetimes::isSafeCXXViewClass(RD) || isTrustedClass(RD))) {
      if (!StaticTableInit) {
        refuse(S, E->getBeginLoc(), Rule::BuildingViewClassWithoutConstructor);
        noteInferredViewClass(S, RD);
      }
    } else if (!StaticTableInit)
      checkBorrowTemporary(E);
    return true;
  }
  // A temporary is held to the same library type rules as a variable
  // (std::function<std::string_view(...)>(f)(s) is as unchecked as a named
  // one). One that a reference variable extends was checked with it; a bare
  // name is refused where it is spelled.
  bool VisitMaterializeTemporaryExpr(MaterializeTemporaryExpr *E) {
    if (E->getExtendingDecl())
      return true;
    if (DisallowedStd Bad = disallowedStdType(E->getType()); Bad && !Bad.IsName)
      banStdType(S, E->getBeginLoc(), Bad);
    return true;
  }
  // std::max({a, b}): what a function returns from the list is not tied to
  // the elements.
  bool VisitCXXStdInitializerListExpr(CXXStdInitializerListExpr *E) {
    QualType T = E->getType();
    if (const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
            T->getAsCXXRecordDecl());
        CTSD && CTSD->getTemplateArgs().size() == 1 &&
        CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
        containsBorrow(CTSD->getTemplateArgs()[0].getAsType()))
      refuse(S, E->getBeginLoc(), Rule::InitializerListReferencesViewsIterators);
    return true;
  }

  bool VisitVAArgExpr(VAArgExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::VaArg);
    return true;
  }
  bool VisitAsmStmt(AsmStmt *A) {
    auto *G = dyn_cast<GCCAsmStmt>(A);
    std::optional<std::string> Why = "";
    if (G) {
      SmallVector<IdentifierInfo *, 4> Names;
      SmallVector<Expr *, 4> Constraints, Exprs, Clobbers;
      for (unsigned I = 0; I < G->getNumOutputs(); ++I) {
        Names.push_back(G->getOutputIdentifier(I));
        Constraints.push_back(G->getOutputConstraintExpr(I));
        Exprs.push_back(G->getOutputExpr(I));
      }
      for (unsigned I = 0; I < G->getNumInputs(); ++I) {
        Names.push_back(G->getInputIdentifier(I));
        Constraints.push_back(G->getInputConstraintExpr(I));
        Exprs.push_back(G->getInputExpr(I));
      }
      for (unsigned I = 0; I < G->getNumClobbers(); ++I)
        Clobbers.push_back(G->getClobberExpr(I));
      Why = whySafeAsmRefused(S.Context,
                              {G->getNumOutputs(), G->getNumLabels(), Names,
                               Constraints, Exprs, Clobbers,
                               G->getAsmStringExpr()});
    }
    if (Why)
      // Not getBeginLoc(), which is empty for this statement.
      refuse(S, A->getAsmLoc(), Rule::InlineAssembly, {*Why});
    return true;
  }
  // A coroutine body is checked as an ordinary function: its locals live in
  // the frame, which does not move, so borrows of them may cross a
  // suspension; its result borrows every argument that can carry a borrow
  // (lifetimes::isSafeCXXCoroutine). What leaves through co_yield or
  // co_return goes to the promise, which the borrow checker does not follow,
  // so it must not carry a borrow (a view of a frame local outlives it).
  void checkCoroutineValue(const Expr *E, StringRef What) {
    if (E && !E->getType()->isDependentType() && containsBorrow(E->getType()))
      ban(S, Rule::CoroutineBorrow, E->getBeginLoc(), What,
          "the borrow checker does not follow it out of the coroutine; "
          "produce an owned value (std::string, not std::string_view)");
  }
  // The caller's borrow checker sees the call that makes the coroutine, not
  // the resumes that run its body later (begin(), ++it): a write through a
  // parameter there could free what the caller still borrows. So the
  // coroutine may only read through what it borrows.
  bool VisitCoroutineBodyStmt(CoroutineBodyStmt *C) {
    // The promise decides when the frame is freed and what the result can
    // reach inside it (get_return_object is given *this), and none of that
    // is checked: only a promise from a trusted header is allowed.
    if (const VarDecl *P = C->getPromiseDecl()) {
      const CXXRecordDecl *RD = P->getType()->getAsCXXRecordDecl();
      if (!P->getType()->isDependentType() &&
          (!RD || !isTrusted(S, RD->getLocation())))
        refuse(S, C->getBeginLoc(), Rule::CoroutineWhosePromiseTypeNotTrusted);
    }
    if (!Fn)
      return true;
    auto ReadsOnly = [](QualType T) {
      // A reference to a class the library's notes declare shareable
      // (ThreadAccess: shareable, std::atomic, safe::guarded): any number of
      // threads may already call its non-const members at once through a
      // std::shared_ptr while others hold borrows from it, so such a call
      // ends no borrow the caller holds (Rust: &T to a Sync T). Only the
      // notes count: not an attribute written in source, not a base's note,
      // not a class inferred to be a monitor.
      if (T->isLValueReferenceType() &&
          isLibrarySyncType(T->getPointeeType().getUnqualifiedType()))
        return true;
      if (T->isReferenceType() || T->isPointerType()) {
        QualType E = T->getPointeeType();
        return E.isConstQualified() &&
               (!containsBorrow(E) || viewPointsAtConst(E));
      }
      return !containsBorrow(T) || viewPointsAtConst(T);
    };
    for (const ParmVarDecl *P : Fn->parameters())
      if (!P->getType()->isDependentType() && !ReadsOnly(P->getType()))
        ban(S, Rule::CoroutineWritesCaller, P->getLocation(),
            "a coroutine parameter it can write through",
            "take it by const reference, a read-only view or by value: the "
            "coroutine runs later, where the caller cannot see its writes");
    if (const auto *MD = dyn_cast<CXXMethodDecl>(Fn);
        MD && MD->isImplicitObjectMemberFunction() && !MD->isConst() &&
        !MD->getParent()->isLambda())
      ban(S, Rule::CoroutineWritesCaller, MD->getLocation(), "a non-const member coroutine",
          "make it const: the coroutine runs later, where the caller cannot "
          "see its writes to the object");
    return true;
  }
  // co_yield v is promise.yield_value(v): a call the coroutine makes to its
  // own promise, not one the program wrote. Only a trusted promise is
  // called this way unchecked; its other members stay off the library list.
  bool TraverseCoyieldExpr(CoyieldExpr *E) {
    WalkUpFromCoyieldExpr(E);
    Expr *Op = E->getOperand();
    const auto *Call = dyn_cast_or_null<CXXMemberCallExpr>(
        Op ? Op->IgnoreImplicit() : nullptr);
    if (Call && Call->getMethodDecl() &&
        isTrusted(S, Call->getMethodDecl()->getLocation())) {
      for (const Expr *A : Call->arguments()) {
        checkCoroutineValue(A, "co_yield of a reference, pointer, view or "
                               "iterator");
        TraverseStmt(const_cast<Expr *>(A));
      }
      return true;
    }
    return TraverseStmt(Op);
  }
  bool VisitCoreturnStmt(CoreturnStmt *C) {
    checkCoroutineValue(C->getOperand(), "co_return of a reference, pointer, "
                                         "view or iterator");
    return true;
  }
  // co_await m.lock() whose awaiter is a view class (it holds the mutex it
  // was built from) and whose result is a reference or a view: the borrow
  // checker reads the result as the call awaiter.await_resume(), which
  // borrows what the awaiter borrows (here the mutex), and checks it like
  // any other borrow of that object. An awaiter that owns what it hands
  // back (a task, whose value comes out of another frame) is not followed.
  static bool awaitResultFollowsView(const CoawaitExpr *E) {
    const Expr *Common = E->getCommonExpr();
    const auto *Resume =
        dyn_cast_or_null<CXXMemberCallExpr>(E->getResumeExpr()
                                                ? E->getResumeExpr()
                                                      ->IgnoreImplicit()
                                                : nullptr);
    if (!Common || !Resume || Resume->getNumArgs() != 0)
      return false;
    const auto *RD = Common->getType()->getAsCXXRecordDecl();
    if (!RD || !lifetimes::isSafeCXXViewClass(RD))
      return false;
    return E->isGLValue() || isTrackedBorrow(E->getType());
  }
  // co_await E: the awaiter decides when the frame resumes and on which
  // thread, and nothing checks it, so every part of it (await_transform or
  // operator co_await, await_ready, await_suspend, await_resume) must come
  // from a trusted header. safe::task's promise takes only another task.
  // What the await hands back comes from the awaited coroutine, which the
  // borrow checker does not follow, so it must be owned.
  bool VisitCoawaitExpr(CoawaitExpr *E) {
    const Expr *Operand = E->getOperand();
    bool Ok = true;
    std::function<void(const Stmt *)> Walk = [&](const Stmt *St) {
      if (!St || !Ok || St == Operand || isa<OpaqueValueExpr>(St))
        return;
      const Decl *Callee = nullptr;
      if (const auto *CE = dyn_cast<CallExpr>(St))
        Callee = CE->getCalleeDecl();
      else if (const auto *CE = dyn_cast<CXXConstructExpr>(St))
        Callee = CE->getConstructor();
      // __builtin_coro_frame() in the handle passed to await_suspend is
      // declared where it is first used.
      if (const auto *FD = dyn_cast_or_null<FunctionDecl>(Callee);
          FD && FD->getBuiltinID())
        Callee = nullptr;
      if (Callee && !isTrusted(S, Callee->getLocation()))
        Ok = false;
      for (const Stmt *C : St->children())
        Walk(C);
    };
    for (const Expr *X : {E->getCommonExpr(), E->getReadyExpr(),
                          E->getSuspendExpr(), E->getResumeExpr()})
      Walk(X);
    const CXXRecordDecl *RD =
        E->getCommonExpr()
            ? E->getCommonExpr()->getType()->getAsCXXRecordDecl()
            : nullptr;
    if (!Ok || !RD || !isTrusted(S, RD->getLocation()))
      refuse(S, E->getKeywordLoc(), Rule::CoAwaitAwaitableNotTrustedHeader);
    else if (!awaitResultFollowsView(E))
      checkCoroutineValue(E, "co_await of a reference, pointer, view or "
                             "iterator");
    return true;
  }

  // std::__function::__value_func and the like: library internals, which
  // the library list does not cover, named in our own code.
  void checkInternalName(const NamedDecl *D, SourceLocation Loc) {
    if (D && D->getIdentifier() && isReservedName(D->getName()) && isInStd(D) &&
        !isTrusted(S, Loc))
      ban(S, Rule::NotOnLibraryList, Loc, ("std::" + D->getName()).str().c_str(),
          "it is a library internal; use the public name");
  }
  bool VisitRecordTypeLoc(RecordTypeLoc TL) {
    checkInternalName(TL.getDecl(), TL.getBeginLoc());
    return true;
  }
  bool VisitEnumTypeLoc(EnumTypeLoc TL) {
    checkInternalName(TL.getDecl(), TL.getBeginLoc());
    return true;
  }
  bool VisitTypedefTypeLoc(TypedefTypeLoc TL) {
    checkInternalName(TL.getDecl(), TL.getBeginLoc());
    return true;
  }
  bool VisitTemplateSpecializationTypeLoc(TemplateSpecializationTypeLoc TL) {
    checkInternalName(TL.getTypePtr()->getTemplateName().getAsTemplateDecl(),
                      TL.getBeginLoc());
    checkAliasUnsafeType(TL.getType(), TL.getBeginLoc(),
                         TL.getType().getAsString());
    return true;
  }

  bool VisitLambdaExpr(LambdaExpr *LE) {
    // The coroutine frame keeps a pointer to the closure, not a copy of its
    // captures, and a closure is usually a temporary gone before the first
    // resume. Parameters are copied into the frame, so they are the way in.
    if (LE->capture_size() > 0 &&
        isa_and_nonnull<CoroutineBodyStmt>(LE->getCallOperator()->getBody())) {
      refuse(S, LE->getBeginLoc(), Rule::CoroutineLambdaCaptures);
      return true;
    }
    if (NamedLambdas.contains(LE))
      return true;
    bool Allowed = AllowedLambdas.contains(LE);
    for (const LambdaCapture &C : LE->captures()) {
      SourceLocation Loc =
          C.getLocation().isValid() ? C.getLocation() : LE->getBeginLoc();
      // [x] of a reference x copies the object it refers to: the closure
      // holds a T, which borrows only if T itself does.
      bool Borrows =
          C.getCaptureKind() == LCK_ByRef || C.getCaptureKind() == LCK_This ||
          (C.capturesVariable() &&
           containsBorrow(
               C.getCaptureKind() == LCK_ByCopy
                   ? C.getCapturedVar()->getType().getNonReferenceType()
                   : C.getCapturedVar()->getType()));
      if (!Borrows)
        continue;
      if (!Allowed) {
        ban(S, Rule::BorrowOutlives, Loc, "a lambda that borrows and may outlive the call",
            "capture by value, or pass the lambda straight to a standard "
            "algorithm or a [[clang::noescape]] parameter");
        return true;
      }
      // The caller's borrow checker cannot see inside the lambda's body, so a
      // lambda may not change an object through a capture: that could
      // invalidate a borrow the caller (or the algorithm running it) holds.
      // A scalar has no inside to invalidate.
      if (C.getCaptureKind() == LCK_This) {
        if (!isInConstMethod(LE) && !CVPredicates.contains(LE))
          refuse(S, Loc, Rule::CapturingThisNonConstMethod);
        continue;
      }
      // A view or iterator that can write, captured even as const, writes
      // through itself.
      if (C.capturesVariable()) {
        QualType VT = C.getCapturedVar()->getType().getNonReferenceType();
        if (lifetimes::isPointerLikeType(VT.getUnqualifiedType()) &&
            !lifetimes::isSafeCXXReadOnlyView(VT)) {
          refuse(S, Loc, Rule::CapturingViewIteratorCanWrite);
          continue;
        }
      }
      if (C.getCaptureKind() == LCK_ByRef && C.capturesVariable()) {
        QualType T = C.getCapturedVar()->getType().getNonReferenceType();
        if (containsBorrow(T)) {
          refuse(S, Loc, Rule::CapturingReferenceViewIteratorReference);
          continue;
        }
        // [algorithms.requirements]: an algorithm calls its function
        // object only before it returns and keeps no copy, so a capture by
        // reference is a borrow for the call; the lifetime analysis checks
        // it as a mutable argument of the call (handleAlgorithmCaptures).
        if (!T.isConstQualified() && !T->isScalarType() &&
            !AlgorithmLambdas.contains(LE))
          refuse(S, Loc, Rule::CapturingNonConstObjectReference);
      }
    }
    return true;
  }

  static bool isInConstMethod(const LambdaExpr *LE) {
    for (const DeclContext *DC = LE->getLambdaClass()->getDeclContext(); DC;
         DC = DC->getParent())
      if (const auto *MD = dyn_cast<CXXMethodDecl>(DC);
          MD && !MD->getParent()->isLambda())
        return MD->isConst();
    return false;
  }

  bool VisitVarDecl(VarDecl *VD) {
    // The initialization analysis follows scalars only. An array or a struct
    // that starts unset needs a value: nothing would see a read of the parts
    // not written yet.
    if (VD->isLocalVarDecl() && VD->hasLocalStorage() &&
        !VD->getType()->isScalarType() &&
        isIndeterminateByDefault(VD->getType()) && startsUnset(VD->getInit()))
      ban(S, Rule::ReadBeforeSet, VD->getLocation(),
          ("a local '" + nameOf(VD) + "' that starts unset").c_str(),
          ("give it a value: " + nameOf(VD) + "{}").c_str());
    if (VD->isLocalVarDecl() && !VD->isStaticLocal() && VD->getInit() &&
        !VD->getType()->isReferenceType() && argvSpanCtor(VD->getInit()))
      ArgvSpanVars.insert(VD);
    if (isNamedLambda(VD))
      return true;
    checkAliasUnsafeType(VD->getType(), VD->getLocation(), nameOf(VD));
    // A sink is written in place as a call's argument, so the call's overlap
    // check sees the container it appends to next to the other arguments.
    if (isGrowingIterator(stdRecordName(VD->getType().getNonReferenceType())))
      refuse(S, VD->getLocation(), Rule::VariableHoldingStdBackInserterStdInserter);
    // std::string s(s), string_view r = r: the object is read before it is
    // built.
    if (const Expr *Init = VD->getInit(); Init && !isa<ParmVarDecl>(VD)) {
      struct Self : RecursiveASTVisitor<Self> {
        const VarDecl *VD;
        bool Found = false;
        bool VisitDeclRefExpr(DeclRefExpr *E) {
          Found |= E->getDecl() == VD;
          return true;
        }
      } F;
      F.VD = VD;
      F.TraverseStmt(const_cast<Expr *>(Init));
      if (F.Found)
        ban(S, Rule::ReadBeforeSet, VD->getLocation(), "a variable named in its own initializer",
            "it is read before it is built");
    }
    if (isa<ParmVarDecl>(VD) || !VD->isLocalVarDecl() || VD->isImplicit())
      return true;
    if (const auto *DD = dyn_cast<DecompositionDecl>(VD);
        DD && (lifetimes::isSafeCXXViewClass(
                   DD->getType().getNonReferenceType()->getAsCXXRecordDecl()) ||
               isTrustedClass(
                   DD->getType().getNonReferenceType()->getAsCXXRecordDecl())))
      refuse(S, VD->getLocation(), Rule::StructuredBindingViewClass);
    // std::array's get<> hands out an element the checker would see only as
    // a part of the hidden copy, not as a view of what the elements borrow.
    if (const auto *DD = dyn_cast<DecompositionDecl>(VD);
        DD && lifetimes::isSafeCXXViewContainer(
                  DD->getType().getNonReferenceType()))
      refuse(S, VD->getLocation(), Rule::StructuredBindingContainerViews);
    // A tuple-like class of our own binds through its get<>, whose borrows
    // into the object are not followed: bind aggregates, std::pair,
    // std::tuple and std::array only.
    if (const auto *DD = dyn_cast<DecompositionDecl>(VD))
      for (const BindingDecl *B : DD->bindings())
        if (B->getHoldingVar()) {
          const auto *RD =
              DD->getType().getNonReferenceType()->getAsCXXRecordDecl();
          if (RD && !isInStd(RD))
            refuse(S, VD->getLocation(), Rule::StructuredBindingThroughGetOurOwn);
          break;
        }
    if (DisallowedStd Bad = disallowedStdType(VD->getType()))
      banStdType(S, VD->getLocation(), Bad);
    if (isa<DecompositionDecl>(VD) &&
        lifetimes::isSafeCXXOwnerClass(
            VD->getType().getNonReferenceType()->getAsCXXRecordDecl()))
      refuse(S, VD->getLocation(), Rule::StructuredBindingGslOwnerClass);
    QualType T = VD->getType();
    if (isMutableBorrowRef(T))
      refuse(S, VD->getLocation(), Rule::NonConstReferenceReferencePointerView);
    if (holdsSeveralDestructingTrusted(T))
      refuse(S, VD->getLocation(), Rule::ContainerOfUnsafeDestructors,
             {"'" + nameOf(VD) + "'"});
    QualType Obj = T.getNonReferenceType();
    if ((containsBorrow(T) && !isTrackedBorrow(T)) ||
        (T->isReferenceType() && containsBorrow(Obj) &&
         !isTrackedBorrow(Obj))) {
      std::string Hint = insertResultHint(S, VD->getInit());
      refuse(S, VD->getLocation(), Rule::BorrowInsideClassVariable,
             {nameOf(VD), Hint});
    }
    return true;
  }

  bool VisitCXXThrowExpr(CXXThrowExpr *E) {
    if (E->getSubExpr() && containsBorrow(E->getSubExpr()->getType()))
      refuse(S, E->getBeginLoc(), Rule::ThrowingReferencePointerViewIterator);
    return true;
  }

  bool VisitCXXPseudoDestructorExpr(CXXPseudoDestructorExpr *E) {
    refuse(S, E->getBeginLoc(), Rule::CallingDestructorHand);
    return true;
  }

  bool VisitBuiltinBitCastExpr(BuiltinBitCastExpr *E) {
    if (containsAnyPointer(E->getType()) ||
        containsAnyPointer(E->getSubExpr()->getType()))
      refuse(S, E->getBeginLoc(), Rule::BitCastTypePointers);
    return true;
  }

  // A local shared_ptr that std::make_shared filled and that is only ever
  // used through -> and * is the one owner of its object: no other copy can
  // hold a borrow a change through it would invalidate.
  llvm::DenseMap<const VarDecl *, bool> SoleOwners;
  bool isSoleOwner(const Expr *Ptr) {
    const auto *DRE = dyn_cast<DeclRefExpr>(Ptr->IgnoreParenImpCasts());
    const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    if (!VD || !VD->isLocalVarDecl() || VD->isStaticLocal() ||
        VD->getType()->isReferenceType() || !VD->getInit() ||
        !isFreshMakeShared(VD->getInit()))
      return false;
    auto [It, New] = SoleOwners.try_emplace(VD, false);
    if (!New)
      return It->second;
    const auto *FD = dyn_cast<FunctionDecl>(VD->getDeclContext());
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        VD->getType()->getAsCXXRecordDecl());
    if (!FD || !FD->getBody() || !CTSD || !CTSD->getTemplateArgs().size() ||
        CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return false;
    // shared_from_this would make a second owner.
    if (const auto *RD =
            CTSD->getTemplateArgs()[0].getAsType()->getAsCXXRecordDecl())
      if (RD->getDefinition() && RD->forallBases([](const CXXRecordDecl *B) {
            return !(isInStd(B) && B->getIdentifier() &&
                     B->getName() == "enable_shared_from_this");
          }) == false)
        return false;
    struct V : RecursiveASTVisitor<V> {
      const VarDecl *VD;
      unsigned Uses = 0, Derefs = 0;
      bool Captured = false;
      // [=] copies the owner without naming it: a second owner.
      bool VisitLambdaExpr(LambdaExpr *E) {
        for (const LambdaCapture &C : E->captures())
          Captured |= C.capturesVariable() && C.getCapturedVar() == VD;
        return true;
      }
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        Uses += E->getDecl() == VD;
        return true;
      }
      bool VisitCallExpr(CallExpr *E) {
        if (auto OC = lifetimes::getSafeCXXCall(E);
            OC && (OC->Op == OO_Arrow || OC->Op == OO_Star) &&
            OC->getNumArgs() == 1)
          if (const auto *D =
                  dyn_cast<DeclRefExpr>(OC->Object->IgnoreParenImpCasts()))
            Derefs += D->getDecl() == VD;
        return true;
      }
    } Vis;
    Vis.VD = VD;
    Vis.TraverseStmt(const_cast<Stmt *>(FD->getBody()));
    return SoleOwners[VD] = !Vis.Captured && Vis.Uses == Vis.Derefs;
  }

  // Copies of a shared_ptr are separate names for one object, so a change
  // through one cannot invalidate borrows taken through another as far as
  // the checker can tell. Like Rust's Rc, a shared object is read-only unless
  // it has no inside to invalidate (a scalar).
  // Access is the number reached through the pointer. It is read or assigned
  // where it stands, like Rust's Cell: a writable reference to it could meet
  // one taken through another copy in a call that writes both from two
  // threads (safe::join), and no signature on the way there would show it.
  void checkSharedAccess(QualType SP, SourceLocation Loc,
                         const Expr *Ptr = nullptr,
                         const Expr *Access = nullptr) {
    if (Ptr && isSoleOwner(Ptr))
      return;
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        SP.getNonReferenceType()->getAsCXXRecordDecl());
    if (!CTSD || CTSD->getTemplateArgs().size() == 0 ||
        CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return;
    QualType T = CTSD->getTemplateArgs()[0].getAsType();
    // A monitor locks every access; an atomic is one indivisible value.
    if (isLibrarySyncType(T) || isMonitorClass(T->getAsCXXRecordDecl()))
      return;
    if (T.isConstQualified())
      return;
    if (!Access || !Access->getType()->isScalarType())
      refuse(S, Loc, Rule::ChangingObjectSharedThroughStdSharedPtr);
    else if (!Access->getType().isConstQualified() && !usedInPlace(Access))
      ban(S, Rule::ChangingObjectSharedThroughStdSharedPtr, Loc,
          "a writable reference to a number shared through std::shared_ptr",
          "another copy of the pointer reaches the same number; read or assign "
          "it directly (*p = x), or share a std::atomic");
  }

  // A const unique_ptr still hands out a non-const object; Safe C++ makes
  // const reach through it, as Rust's &Box<T> does.
  void checkConstOwnerAccess(QualType UP, SourceLocation Loc) {
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        UP.getNonReferenceType()->getAsCXXRecordDecl());
    if (!CTSD || CTSD->getTemplateArgs().size() == 0 ||
        CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return;
    QualType T = CTSD->getTemplateArgs()[0].getAsType();
    if (!T.isConstQualified() && !T->isScalarType())
      refuse(S, Loc, Rule::ReachingNonConstObjectThroughConst);
  }

  // Temporaries that cannot carry a borrow anywhere: a result thrown away
  // (m.insert(x);) or one a plain field is read from (m.insert(x).second).
  llvm::SmallPtrSet<const Expr *, 8> HarmlessTemps;
  // (void)m.insert(x) discards the result as m.insert(x); does.
  static const Expr *tempCore(const Expr *E) {
    while (true) {
      E = E->IgnoreImplicit();
      if (const auto *EWC = dyn_cast<ExprWithCleanups>(E))
        E = EWC->getSubExpr()->IgnoreImplicit();
      const auto *CE = dyn_cast<ExplicitCastExpr>(E->IgnoreParens());
      if (!CE || CE->getCastKind() != CK_ToVoid)
        return E;
      E = CE->getSubExpr()->IgnoreParens();
    }
  }
  // s[i] read as a value is fine; any other use of a non-const s[i] can write
  // s[s.size()], the terminator c_str() relies on.
  llvm::SmallPtrSet<const Expr *, 8> ReadSubscripts;
  // Conversions to a private base that only reach a member the owner class
  // re-exports with a using-declaration.
  llvm::SmallPtrSet<const Expr *, 8> UsingBaseCasts;
  // The system [[gsl::Owner]] class whose 'using Base::m;' names the
  // member, if any: that class vouches for it, not the base that declares it.
  static const CXXRecordDecl *usingOwnerClass(const MemberExpr *ME) {
    const auto *USD = dyn_cast<UsingShadowDecl>(ME->getFoundDecl().getDecl());
    const auto *RD =
        USD ? dyn_cast<CXXRecordDecl>(USD->getIntroducer()->getDeclContext())
            : nullptr;
    return lifetimes::isSafeCXXSystemOwnerClass(RD) ? RD : nullptr;
  }
  const CXXRecordDecl *usingOwnerOfCall() const {
    const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(CurCall);
    const auto *ME =
        MC ? dyn_cast<MemberExpr>(MC->getCallee()->IgnoreParens()) : nullptr;
    return ME ? usingOwnerClass(ME) : nullptr;
  }
  // The owner class whose object a member expression reaches into.
  static const CXXRecordDecl *ownerOfObject(const MemberExpr *ME) {
    QualType T = ME->getBase()->getType();
    if (ME->isArrow())
      T = T->getPointeeType();
    const auto *RD = T.isNull() ? nullptr : T->getAsCXXRecordDecl();
    return lifetimes::isSafeCXXOwnerClass(RD) ? RD : nullptr;
  }

  bool VisitImplicitCastExpr(ImplicitCastExpr *E) {
    if (E->getCastKind() == CK_LValueToRValue)
      ReadSubscripts.insert(E->getSubExpr()->IgnoreParens());
    // A friend outside the class may convert to a private base, and then
    // rebind the view it is; only the owner's own code may.
    if (E->getCastKind() == CK_DerivedToBase ||
        E->getCastKind() == CK_UncheckedDerivedToBase) {
      QualType T = E->getSubExpr()->getType();
      if (T->isPointerType())
        T = T->getPointeeType();
      const auto *RD = T->getAsCXXRecordDecl();
      // The path's first step is a base specifier of RD itself.
      if (RD && E->path_size() && !isMemberOf(RD) &&
          !UsingBaseCasts.contains(E) &&
          lifetimes::isSafeCXXOwnerPrivateBase(RD, **E->path_begin()))
        refuse(S, E->getExprLoc(), Rule::ConvertingGslOwnerClassPrivateBase);
    }
    return true;
  }
  void checkStringSubscript(const lifetimes::SafeCXXCall &OC) {
    if (OC.getOperator() != OO_Subscript || OC.getNumArgs() != 2 ||
        stdRecordName(OC.getArg(0)->getType()) != "basic_string" ||
        ReadSubscripts.contains(OC.Call))
      return;
    if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(OC.getDirectCallee());
        MD && !MD->isConst())
      refuse(S, OC.getBeginLoc(), Rule::WritingStdStringThrough);
  }

  bool VisitCompoundStmt(CompoundStmt *CS) {
    for (const Stmt *St : CS->body())
      if (const auto *E = dyn_cast<Expr>(St))
        HarmlessTemps.insert(tempCore(E));
    return true;
  }
  // A statement that is not a block, as a loop or if body
  // (for (...) s.insert(x);), discards its result the same way.
  void noteDiscarded(const Stmt *St) {
    if (const auto *E = dyn_cast_or_null<Expr>(St))
      HarmlessTemps.insert(tempCore(E));
  }
  bool VisitIfStmt(IfStmt *St) {
    noteGetenvIf(St);
    noteDiscarded(St->getThen());
    noteDiscarded(St->getElse());
    return true;
  }
  bool VisitForStmt(ForStmt *St) {
    noteDiscarded(St->getBody());
    noteDiscarded(St->getInc());
    return true;
  }
  bool VisitCXXForRangeStmt(CXXForRangeStmt *St) {
    noteArgvRangeFor(St);
    // The loop's hidden iterator gets the rule a named one gets: an iterator
    // class that holds its borrow inside (std::filesystem::path::iterator)
    // is not followed, so the body could change the range under it.
    if (const VarDecl *Begin = St->getBeginStmt()
                                   ? dyn_cast_or_null<VarDecl>(
                                         St->getBeginStmt()->getSingleDecl())
                                   : nullptr) {
      QualType T = Begin->getType();
      if (containsBorrow(T) && !isTrackedBorrow(T))
        refuse(S, St->getRangeInit()->getBeginLoc(), Rule::RangeForLoopWhoseIteratorHolds);
      // With unchecked library iterators (or pointers) nothing but end()
      // stops the walk. A bounded iterator (vector, span) checks every step
      // against its own container and traps; an iterator class of our own is
      // checked code. A class in a system header or an __unsafe class, or a
      // begin() and end() both marked __unsafe, vouch for the pair as the
      // library does.
      const auto *RD = St->getRangeInit()
                           ->getType()
                           .getNonReferenceType()
                           ->getAsCXXRecordDecl();
      auto CalleeOf = [](const DeclStmt *DS) -> const FunctionDecl * {
        const auto *VD =
            DS ? dyn_cast_or_null<VarDecl>(DS->getSingleDecl()) : nullptr;
        const auto *CE =
            VD && VD->getInit()
                ? dyn_cast<CallExpr>(VD->getInit()->IgnoreImplicit())
                : nullptr;
        return CE ? CE->getDirectCallee() : nullptr;
      };
      const FunctionDecl *B = CalleeOf(St->getBeginStmt());
      const FunctionDecl *E = CalleeOf(St->getEndStmt());
      if (RD && (T->isPointerType() || isUncheckedStdIterator(T)) &&
          !isTrusted(S, RD->getLocation()) && !isTrustedClass(RD) &&
          !(B && E && isSuppressed(B) && isSuppressed(E)) &&
          !rangeOfOneContainer(RD, {B, E}))
        banSplitRange(S, St->getRangeInit()->getBeginLoc());
    }
    noteDiscarded(St->getBody());
    return true;
  }
  bool VisitWhileStmt(WhileStmt *St) {
    noteDiscarded(St->getBody());
    return true;
  }
  bool VisitDoStmt(DoStmt *St) {
    noteDiscarded(St->getBody());
    return true;
  }
  bool VisitSwitchCase(SwitchCase *St) {
    noteDiscarded(St->getSubStmt());
    return true;
  }
  bool VisitLabelStmt(LabelStmt *St) {
    noteDiscarded(St->getSubStmt());
    return true;
  }

  // Whether the function being checked is RD's own code: a member, a lambda
  // inside one, or a friend defined in the class.
  // A default member initializer being checked: the class it belongs to.
  const CXXRecordDecl *FieldInitOf = nullptr;
  // operator-> results used at once as the object of a member access.
  llvm::SmallPtrSet<const Expr *, 4> ArrowBases;

  // Code of RD: its members, friends defined in it, members of classes nested
  // in it or derived from it, and its default member initializers.
  bool isCodeOf(const CXXRecordDecl *RD) {
    const CXXRecordDecl *C = FieldInitOf;
    if (!C) {
      const FunctionDecl *FD = Fn;
      while (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD)) {
        if (!MD->getParent()->isLambda())
          break;
        FD = dyn_cast<FunctionDecl>(MD->getParent()->getDeclContext());
      }
      if (!FD)
        return false;
      if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
        C = MD->getParent();
      else if (FD->getFriendObjectKind())
        C = dyn_cast<CXXRecordDecl>(FD->getLexicalDeclContext());
    }
    for (; C; C = dyn_cast<CXXRecordDecl>(C->getDeclContext()))
      if (C->getCanonicalDecl() == RD->getCanonicalDecl() ||
          (C->hasDefinition() && !C->isBeingDefined() && C->isDerivedFrom(RD)))
        return true;
    return false;
  }

  void checkTrustedMember(const ValueDecl *D, SourceLocation Loc) {
    const auto *VD = dyn_cast<VarDecl>(D);
    if (!isa<FieldDecl>(D) && !(VD && VD->isStaticDataMember()))
      return;
    const auto *RD = dyn_cast<CXXRecordDecl>(D->getDeclContext());
    if (!isTrustedClass(RD))
      return;
    if (VD && !isRawTrustedStatic(VD))
      return;
    if (!isCodeOf(RD))
      refuse(S, Loc, Rule::Field_UnsafeClassReachedOutsideClass);
    else if (VD || isRawTrustedField(cast<FieldDecl>(D)))
      refuse(S, Loc, Rule::UnsafeClassRawFieldInCheckedMember, {nameOf(D)});
  }

  bool VisitExpr(Expr *E) {
    // A raw pointer to an __unsafe class could be freed, kept or stepped
    // past the object; 'this' and an operator-> used at once are the only
    // ones checked code sees.
    QualType T = E->getType();
    if (T.isNull() || !T->isPointerType() ||
        !isTrustedClass(T->getPointeeType()->getAsCXXRecordDecl()) ||
        isa<CXXThisExpr>(E->IgnoreParenImpCasts()) || ArrowBases.contains(E) ||
        E->isNullPointerConstant(Ctx, Expr::NPC_ValueDependentIsNotNull))
      return true;
    if (const auto *ICE = dyn_cast<ImplicitCastExpr>(E);
        ICE && (ICE->getCastKind() == CK_LValueToRValue ||
                ICE->getCastKind() == CK_NoOp ||
                ICE->getCastKind() == CK_DerivedToBase ||
                ICE->getCastKind() == CK_UncheckedDerivedToBase))
      return true; // reported on the operand
    refuse(S, E->getBeginLoc(), Rule::RawPointer_UnsafeClass);
    return true;
  }

  bool isMemberOf(const CXXRecordDecl *RD) {
    const FunctionDecl *FD = Fn;
    while (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD)) {
      if (!MD->getParent()->isLambda())
        break;
      FD = dyn_cast<FunctionDecl>(MD->getParent()->getDeclContext());
    }
    if (!FD)
      return false;
    const CXXRecordDecl *Own = RD->getCanonicalDecl();
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && MD->getParent()->getCanonicalDecl() == Own)
      return true;
    const auto *Lex = dyn_cast<CXXRecordDecl>(FD->getLexicalDeclContext());
    return FD->getFriendObjectKind() && Lex && Lex->getCanonicalDecl() == Own;
  }

  // obj.*pm into an owner class reaches a field with no member expression.
  bool checkOwnerMemberPointer(BinaryOperator *E) {
    if (const auto *MPT = E->getRHS()->getType()->getAs<MemberPointerType>())
      // A method pointer too: a private '__unsafe' method can be reached
      // through one taken by explicit instantiation.
      if (lifetimes::isSafeCXXOwnerClass(MPT->getMostRecentCXXRecordDecl()))
        refuse(S, E->getOperatorLoc(), Rule::PointerMemberGslOwnerClass);
    return true;
  }

  // p->m through a const unique_ptr: a const method or nothing.
  bool VisitMemberExpr(MemberExpr *ME) {
    // A static data member named through an object (o.p).
    if (const auto *VD = dyn_cast<VarDecl>(ME->getMemberDecl()))
      checkLibraryVariable(VD, ME->getMemberLoc(), ME);
    // o.size() where the owner says 'using Base::size;': the conversion to
    // the private base is the compiler's own, as in a forwarding method.
    if (const CXXRecordDecl *RD = usingOwnerClass(ME))
      if (const auto *IC =
              dyn_cast<ImplicitCastExpr>(ME->getBase()->IgnoreParens())) {
        QualType T = IC->getSubExpr()->getType();
        if (T->isPointerType())
          T = T->getPointeeType();
        if (const auto *Sub = T->getAsCXXRecordDecl();
            Sub && Sub->getCanonicalDecl() == RD->getCanonicalDecl())
          UsingBaseCasts.insert(IC);
      }
    checkTrustedMember(ME->getMemberDecl(), ME->getMemberLoc());
    // The borrow checker keeps what such a field's objects borrow in the
    // field's own origin only for this->f, and checks there that nothing
    // local escapes into it. Through another object (o.f) a borrow given to
    // the objects would not be recorded on o.
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
        F && isTrustedClass(dyn_cast<CXXRecordDecl>(F->getParent())) &&
        isTrustedOwnerField(F->getType()) &&
        !isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()))
      refuse(S, ME->getMemberLoc(), Rule::StdUniquePtrStdVectorField_Unsafe);
    if (ME->isArrow())
      for (const Expr *B = ME->getBase();;) {
        ArrowBases.insert(B);
        const Expr *N = B->IgnoreParens();
        if (const auto *ICE = dyn_cast<ImplicitCastExpr>(N))
          N = ICE->getSubExpr();
        if (N == B)
          break;
        B = N;
      }
    // An owner class's raw storage: what is live in it is the class's own
    // invariant, which only its '__unsafe' code keeps (a checked copy of the
    // pointer would be freed twice).
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl())) {
      if (isOwnerStorageField(F))
        refuse(S, ME->getMemberLoc(), Rule::OwnerRawStorageInCheckedCode,
               {nameOf(F)});
      // Its other fields (the count, say) are what its '__unsafe' methods
      // trust, so only the class itself may set them, as in a Rust module.
      else if (const CXXRecordDecl *O = ownerOfField(F); O && !isMemberOf(O))
        refuse(S, ME->getMemberLoc(), Rule::FieldGslOwnerClassReachedOutside);
      // A field an owner inherits is its storage too: writing a base's
      // pointer from outside would leave the owner holding a dangling one.
      else if (const CXXRecordDecl *O = ownerOfObject(ME);
               O &&
               O->getCanonicalDecl() != F->getParent()->getCanonicalDecl() &&
               !isMemberOf(O))
        refuse(S, ME->getMemberLoc(), Rule::FieldGslOwnerClassReachedOutside);
    }
    // A view class's borrow fields are read through its methods, which the
    // checker ties to what it borrows; a field read from outside is not.
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
        F &&
        lifetimes::isSafeCXXViewClass(
            dyn_cast<CXXRecordDecl>(F->getParent())) &&
        containsBorrow(F->getType()) &&
        !isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()) &&
        // A [[clang::lifetime(p)]] field is read as what the object borrows
        // under p; inside the class, any field is read as everything the
        // object borrows.
        !lifetimes::getFieldLifetimeParam(F) &&
        !isMemberOf(cast<CXXRecordDecl>(F->getParent())))
      refuse(S, ME->getMemberLoc(), Rule::ReadingViewClassSBorrowOutside);
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
        F && !containsBorrow(F->getType()))
      HarmlessTemps.insert(tempCore(ME->getBase()));
    auto OC = lifetimes::getSafeCXXCall(ME->getBase()->IgnoreParenImpCasts());
    if (!ME->isArrow() || !OC || OC->getOperator() != OO_Arrow ||
        OC->getNumArgs() == 0)
      return true;
    QualType Written = OC->getArg(0)->IgnoreParenImpCasts()->getType();
    StringRef N = stdRecordName(Written);
    bool Shared = N == "shared_ptr";
    if (!Shared && (N != "unique_ptr" || !Written.isConstQualified()))
      return true;
    // A const method changes nothing.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(ME->getMemberDecl());
        MD && MD->isConst())
      return true;
    // A scalar field has no inside for a write to invalidate.
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
        F &&
        ((!Shared && F->getType()->isScalarType()) ||
         // Read only, as (*p).f may be.
         (!Shared && !F->getType()->isReferenceType() && usedOnlyAsConst(ME))))
      return true;
    if (Shared)
      checkSharedAccess(Written, ME->getBeginLoc(), OC->getArg(0), ME);
    else
      checkConstOwnerAccess(Written, ME->getBeginLoc());
    return true;
  }

  void checkBorrowTemporary(const Expr *E) {
    QualType T = E->getType();
    // A lambda is held to the lambda rules instead.
    if (const auto *RD = T->getAsCXXRecordDecl(); RD && RD->isLambda())
      return;
    // std::back_inserter(v) handed to an algorithm: making it already counts
    // as changing v, and the temporary ends with the call.
    if (isGrowingIterator(stdRecordName(T)))
      return;
    if (HarmlessTemps.contains(E))
      return;
    // std::format_string views its literal, which lives in static storage
    // (the constructor is consteval), and the temporary ends with the call.
    if (stdRecordName(T) == "basic_format_string")
      return;
    if (E->isPRValue() && holdsSeveralDestructingTrusted(T))
      refuse(S, E->getBeginLoc(), Rule::ContainerOfUnsafeDestructors,
             {"this temporary"});
    if (E->isPRValue() && T->isRecordType() && containsBorrow(T) &&
        !isTrackedBorrow(T)) {
      std::string Hint = insertResultHint(S, E);
      ban(S, Rule::BorrowInsideClassVariable, E->getBeginLoc(), "a temporary of a class that holds a borrow",
          Hint.empty() ? "the checker cannot follow the borrow inside it; pass "
                         "the reference, view or iterator itself"
                       : Hint);
    }
  }

  const Expr *CurCall = nullptr;
  const FunctionDecl *Fn = nullptr;

  // A container of views gains borrows only through its own variable (or a
  // temporary): the checker adds what goes in to that variable, and could
  // not to one reached through a reference, a ?: or std::move.
  static bool namesContainerVariable(const Expr *E) {
    E = E->IgnoreParenImpCasts();
    if (isa<MaterializeTemporaryExpr>(E) || E->isPRValue())
      return true;
    // this->f for a std::unique_ptr or std::vector field of __unsafe objects:
    // the field has its own origin, as a variable does (isTrustedOwnerField).
    if (const auto *ME = dyn_cast<MemberExpr>(E))
      if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl()))
        return isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()) &&
               isTrustedClass(dyn_cast<CXXRecordDecl>(F->getParent())) &&
               isTrustedOwnerField(F->getType());
    const auto *DRE = dyn_cast<DeclRefExpr>(E);
    const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    // A [[clang::lifetime_capture_by]] target names the caller's variable
    // (callers must pass one), and what goes in reaches its escape check.
    if (const auto *P = dyn_cast_if_present<ParmVarDecl>(VD))
      if (const auto *PFD = dyn_cast<FunctionDecl>(P->getDeclContext());
          PFD && lifetimes::isSafeCXXOutParam(PFD, P))
        return true;
    return VD && !VD->getType()->isReferenceType();
  }

  // Where new borrows given to an __unsafe class object reach what the
  // checker follows (FactsGenerator's getSafeCXXTrustedTarget): its variable
  // (a reference parameter is the caller's variable), the object itself in
  // its own code, a temporary, or an element through its container's
  // variable. A local reference (Cursor &r = c; r = Cursor(s)) would take
  // the borrows alone and leave c unchanged.
  static bool namesTrustedObject(const Expr *E) {
    E = E->IgnoreParenImpCasts();
    if (isa<MaterializeTemporaryExpr, CXXThisExpr, MemberExpr>(E) ||
        (E->isPRValue() && !E->getType()->isPointerType()))
      return true;
    if (const auto *UO = dyn_cast<UnaryOperator>(E);
        UO && UO->getOpcode() == UO_Deref &&
        isa<CXXThisExpr>(UO->getSubExpr()->IgnoreParenImpCasts()))
      return true;
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E))
      if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl()))
        return !VD->getType()->isReferenceType() || isa<ParmVarDecl>(VD);
    if (const Expr *Obj = lifetimes::getSafeCXXElementContainer(E))
      return namesContainerVariable(Obj);
    // u->Reset(s) on a std::unique_ptr or std::shared_ptr variable.
    if (auto OC = lifetimes::getSafeCXXCall(E);
        OC && OC->getOperator() == OO_Arrow && OC->getNumArgs() == 1 &&
        lifetimes::isSafeCXXViewContainer(OC->getArg(0)->getType()))
      return namesContainerVariable(OC->getArg(0));
    return false;
  }

  // A call that may give an __unsafe class object new borrows (the object
  // of its non-const member, an argument for a non-const reference to it,
  // when another argument can lend one) must name the object where the
  // checker adds them. Assignment is checkViewElementAssign's. CE is a call
  // or a constructor call (Setter x(r, s) gives r borrows as Set(r, s) does).
  void checkTrustedTargets(const Expr *CE, const FunctionDecl *FD,
                           ArrayRef<const Expr *> Args) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (auto OC = lifetimes::getSafeCXXCall(CE);
        OC && OC->getOperator() == OO_Equal)
      return;
    // The call's operands, the object first, each with whether it may be
    // given borrows and whether it may lend some.
    struct Operand {
      const Expr *E;
      bool Target, Lends;
    };
    SmallVector<Operand, 4> Ops;
    auto IsTrustedRef = [](QualType T) {
      return T->isReferenceType() &&
             !T.getNonReferenceType().isConstQualified() &&
             isTrustedClass(T.getNonReferenceType()->getAsCXXRecordDecl());
    };
    // An initializer_list lends its backing array (FactsGenerator).
    auto LendsAs = [](QualType T) {
      return T->isReferenceType() || T->isPointerType() || containsBorrow(T) ||
             stdRecordName(T) == "initializer_list";
    };
    bool ObjTarget = MD && MD->isImplicitObjectMemberFunction() &&
                     !MD->isConst() && isTrustedClass(MD->getParent());
    unsigned First = 0;
    if (const auto *MCE = dyn_cast<CXXMemberCallExpr>(CE)) {
      if (const Expr *Obj = MCE->getImplicitObjectArgument())
        Ops.push_back({Obj, ObjTarget, true});
    } else if (isa<CXXOperatorCallExpr>(CE) && MD &&
               MD->isImplicitObjectMemberFunction() && !Args.empty()) {
      Ops.push_back({Args[0], ObjTarget, true});
      First = 1;
    }
    for (unsigned I = First; I < Args.size(); ++I) {
      unsigned P = I - First;
      if (P < FD->getNumParams()) {
        QualType T = FD->getParamDecl(P)->getType();
        Ops.push_back({Args[I], IsTrustedRef(T), LendsAs(T)});
      } else
        Ops.push_back({Args[I], false, true});
    }
    for (unsigned I = 0; I < Ops.size(); ++I) {
      if (!Ops[I].Target || namesTrustedObject(Ops[I].E))
        continue;
      bool Others = false;
      for (unsigned J = 0; J < Ops.size(); ++J)
        Others |= J != I && Ops[J].Lends;
      if (Others) {
        refuse(S, Ops[I].E->getBeginLoc(), Rule::Giving_UnsafeClassObjectBorrowsThrough);
        return;
      }
    }
  }

  // An inner container read through its outer one's variable: v[0] in
  // v[0][1], (*o)[1]. The accessor hands out a view that no write can go
  // through (assigning it, binding it to a non-const reference and giving it
  // to a capture target are each refused), so v still holds every borrow.
  static bool isInnerContainer(const Expr *E) {
    E = E->IgnoreParenImpCasts();
    const Expr *Obj = nullptr;
    const CXXMethodDecl *MD = nullptr;
    if (const auto *MCE = dyn_cast<CXXMemberCallExpr>(E)) {
      Obj = MCE->getImplicitObjectArgument();
      MD = MCE->getMethodDecl();
    } else if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(E);
               OC && OC->getNumArgs() >= 1) {
      Obj = OC->getArg(0);
      MD = dyn_cast_or_null<CXXMethodDecl>(OC->getDirectCallee());
    }
    return Obj && MD && E->isGLValue() && isInStd(MD) &&
           lifetimes::isSafeCXXElementAccessor(*MD) &&
           lifetimes::isSafeCXXViewContainer(
               Obj->IgnoreParenImpCasts()->getType()) &&
           (namesContainerVariable(Obj) || isInnerContainer(Obj));
  }

  // A library call that may change a container of views (a non-const method,
  // or one taking it by non-const reference) must be given its variable.
  void checkViewContainerTargets(const FunctionDecl *FD,
                                 ArrayRef<const Expr *> Args, unsigned Shift) {
    if (!isInStd(FD))
      return;
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    for (unsigned I = 0; I < Args.size(); ++I) {
      // A method of an internal base (optional::reset) is given the
      // container through a cast.
      if (!lifetimes::isSafeCXXViewContainer(
              Args[I]->IgnoreParenImpCasts()->getType()))
        continue;
      bool Changes;
      const Expr *Named = Args[I];
      if (I < Shift) {
        Changes = MD && MD->isInstance() && !MD->isConst();
        // *std::move(o) and std::move(o).value() hand out the element *o
        // does; the assignment to it is checked on o
        // (getSafeCXXElementContainer).
        if (MD && lifetimes::isSafeCXXElementAccessor(*MD)) {
          Named = lifetimes::ignoreStdReferenceCasts(Named);
          Changes = Changes && !isInnerContainer(Args[I]);
        }
      } else {
        if (I - Shift >= FD->getNumParams())
          continue;
        QualType P = FD->getParamDecl(I - Shift)->getType();
        Changes = P->isLValueReferenceType() &&
                  !P.getNonReferenceType().isConstQualified();
      }
      // A std::pmr container rebuilds what enters it on its own resource and
      // keeps that resource (FactsGenerator adds no borrow), so a change
      // through a field, an element or a reference loses nothing.
      if (Changes && !namesContainerVariable(Named) &&
          !lifetimes::isSafeCXXPmrOnlyBorrow(
              Args[I]->getType().getNonReferenceType()))
        refuse(S, Args[I]->getBeginLoc(), Rule::ChangingContainerViewsThroughVariable);
    }
  }

  // Whether E may be a container inside another one. A name, a field and a
  // temporary have an origin of their own; what a call returns (v[0],
  // *v.begin()) may be a part of a container, and so may anything not listed.
  static bool mayBeInnerContainer(const Expr *E) {
    E = lifetimes::ignoreStdReferenceCasts(E)->IgnoreParenImpCasts();
    if (isa<DeclRefExpr, MemberExpr, MaterializeTemporaryExpr>(E) ||
        E->isPRValue())
      return false;
    if (const auto *CO = dyn_cast<ConditionalOperator>(E))
      return mayBeInnerContainer(CO->getTrueExpr()) ||
             mayBeInnerContainer(CO->getFalseExpr());
    if (const auto *BO = dyn_cast<BinaryOperator>(E);
        BO && BO->getOpcode() == BO_Comma)
      return mayBeInnerContainer(BO->getRHS());
    if (const auto *CE = dyn_cast<ExplicitCastExpr>(E))
      return mayBeInnerContainer(CE->getSubExpr());
    if (const auto *UO = dyn_cast<UnaryOperator>(E);
        UO && UO->getOpcode() == UO_Deref)
      return mayPointAtInnerContainer(UO->getSubExpr());
    return true;
  }

  // The address of an element is refused (AddrOf rules), so a pointer that has
  // a name points at a whole container; one a call returns (v.data()) may not.
  static bool mayPointAtInnerContainer(const Expr *P) {
    P = P->IgnoreParenImpCasts();
    if (isa<DeclRefExpr, MemberExpr, CXXThisExpr>(P))
      return false;
    if (const auto *UO = dyn_cast<UnaryOperator>(P);
        UO && UO->getOpcode() == UO_AddrOf)
      return mayBeInnerContainer(UO->getSubExpr());
    return true;
  }

  // The same for the object of a member call (v[0].push_back(s)): a store
  // through a part of a container is not recorded on the whole.
  void checkViewContainerObject(const FunctionDecl *FD, const Expr *Obj) {
    if (!Obj)
      return;
    QualType T = Obj->IgnoreParenImpCasts()->getType();
    if (!T->isPointerType()) {
      if (mayBeInnerContainer(Obj))
        checkViewContainerTargets(FD, Obj, /*Shift=*/1);
      return;
    }
    if (!mayPointAtInnerContainer(Obj))
      return;
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    T = T->getPointeeType();
    if (MD && MD->isInstance() && !MD->isConst() && isInStd(FD) &&
        lifetimes::isSafeCXXViewContainer(T) &&
        !lifetimes::isSafeCXXPmrOnlyBorrow(T))
      refuse(S, Obj->getBeginLoc(),
             Rule::ChangingContainerViewsThroughVariable);
  }

  // A callable that may take elements by non-const reference and lends
  // borrows can give them to each __unsafe class element an algorithm hands
  // it. The checker adds those borrows to the container variable the range
  // names (ranges::for_each(v, f), for_each(v.begin(), v.end(), f)); a span,
  // a reference or another iterator would take them alone.
  void checkTrustedElementCallbacks(
      const FunctionDecl *FD, ArrayRef<const Expr *> Args, unsigned Shift,
      llvm::function_ref<lifetimes::LibraryParam(unsigned)> RoleOf) {
    using lifetimes::LibraryParamRole;
    if (!isInStd(FD))
      return;
    bool Lends = false;
    for (unsigned I = Shift; I < Args.size(); ++I) {
      QualType T = Args[I]->getType().getNonReferenceType();
      Lends |= lifetimes::callableMayWriteArgs(T) && containsBorrow(T);
    }
    if (!Lends)
      return;
    for (unsigned I = Shift; I < Args.size(); ++I) {
      QualType E = lifetimes::getSafeCXXViewSource(
          Args[I]->getType().getNonReferenceType());
      if (E.isNull() || E.isConstQualified() ||
          !isTrustedClass(E->getAsCXXRecordDecl()))
        continue;
      LibraryParamRole Role = RoleOf(I).Role;
      if (Role == LibraryParamRole::RangeEnd ||
          Role == LibraryParamRole::Output)
        continue;
      const Expr *X = Args[I];
      if (Role == LibraryParamRole::RangeBegin) {
        StringRef N;
        X = rangeEndOf(X, N) ? rangeBaseOf(X) : nullptr;
      }
      if (X &&
          lifetimes::isSafeCXXViewContainer(
              X->IgnoreParenImpCasts()->getType()) &&
          namesContainerVariable(X))
        continue;
      refuse(S, Args[I]->getBeginLoc(), Rule::CallableMayGiveBorrows_UnsafeClass);
      return;
    }
  }

  // A way to write the elements of a container of views other than the
  // container itself: an iterator or span whose elements are not const.
  static bool isMutableViewChannel(QualType T) {
    T = T.getNonReferenceType();
    QualType E = lifetimes::getSafeCXXViewSource(T);
    if (E.isNull() || lifetimes::isSafeCXXViewContainer(T))
      return false;
    return !lifetimes::isSafeCXXReadOnlyView(T);
  }

  // The library may write elements through an iterator or span it is given
  // only by permuting them; anything else (std::fill, std::copy into
  // v.begin(), std::ranges::fill(span, t)) could store a view the
  // container's borrows do not include. An inserter would add one.
  void checkViewChannelArgs(const FunctionDecl *FD,
                            ArrayRef<const Expr *> Args, unsigned Shift) {
    if (!isInStd(FD) || (FD->isOverloadedOperator() && !isa<CXXMethodDecl>(FD)))
      return;
    StringRef N = calledName(FD);
    if (N == "back_inserter" || N == "front_inserter" || N == "inserter") {
      for (const Expr *A : Args)
        if (lifetimes::isSafeCXXViewContainer(A->getType()))
          refuse(S, A->getBeginLoc(), Rule::InserterIntoContainerViews);
      return;
    }
    // The container's own methods and constructors, and those of its
    // iterators and spans, only read the iterators they are given.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD)) {
      QualType Cls = S.Context.getCanonicalTagType(MD->getParent());
      if (!lifetimes::getSafeCXXViewSource(Cls).isNull() ||
          lifetimes::isLibraryIteratorType(Cls))
        return;
    }
    static const llvm::StringSet<> Permutes = {
        // Read only.
        "begin", "end", "cbegin", "cend", "rbegin", "rend", "crbegin",
        "crend", "next", "prev", "distance", "advance", "size", "ssize",
        "empty", "data", "as_const", "find", "find_if",
        "find_if_not", "find_end", "find_first_of", "count", "count_if",
        "all_of", "any_of", "none_of", "for_each", "for_each_n", "equal",
        "mismatch", "search", "search_n", "adjacent_find", "lower_bound",
        "upper_bound", "equal_range", "binary_search", "min_element",
        "max_element", "minmax_element", "is_sorted", "is_sorted_until",
        "is_partitioned", "partition_point", "is_heap", "is_heap_until",
        "contains", "starts_with", "ends_with", "lexicographical_compare",
        "is_permutation", "includes",
        // Permute within one range.
        "sort", "stable_sort", "partial_sort", "nth_element", "reverse",
        "rotate", "shuffle", "partition", "stable_partition", "unique",
        "remove", "remove_if", "make_heap", "push_heap", "pop_heap",
        "sort_heap", "next_permutation", "prev_permutation",
        "inplace_merge"};
    // std::move(x) and std::forward<T>(x) only cast; the algorithm
    // std::move(first, last, out) writes.
    if (Permutes.contains(N) ||
        ((N == "move" || N == "forward") && Args.size() == Shift + 1))
      return;
    for (unsigned I = Shift; I < Args.size(); ++I)
      if (isMutableViewChannel(Args[I]->getType())) {
        refuse(S, Args[I]->getBeginLoc(), Rule::HandingIteratorSpanCanWriteViews);
        return;
      }
  }

  // An element of a container of views is replaced through the container's
  // variable (o.value() = t, *o = t, v[i] = t), where the checker adds the
  // new borrows to the container. Through any other reference (an iterator,
  // a span) it could not.
  void checkViewElementAssign(const Expr *LHS, SourceLocation Loc) {
    QualType T = LHS->getType();
    if (!lifetimes::isSafeCXXElementView(T))
      return;
    const Expr *E = lifetimes::getSafeCXXWriteTarget(LHS);
    if (isTrustedClass(T.getNonReferenceType()->getAsCXXRecordDecl())) {
      // Unlike a view, an __unsafe class object may be named by a local
      // non-const reference.
      if (!namesTrustedObject(E))
        refuse(S, Loc, Rule::Assigning_UnsafeClassObjectThroughReference);
      return;
    }
    if (isa<DeclRefExpr>(E) || isa<MemberExpr>(E))
      return;
    if (const Expr *Obj = lifetimes::getSafeCXXElementContainer(E);
        Obj && namesContainerVariable(Obj))
      return;
    refuse(S, Loc, Rule::AssigningViewThroughReference);
  }

  // A view class's borrows are set by its constructor and nowhere else.
  void checkViewFieldAssign(const Expr *LHS, SourceLocation Loc) {
    // The borrow checker follows a write to one named object; c ? a : b is
    // either, so it cannot say which now borrows.
    if (isa<AbstractConditionalOperator>(
            lifetimes::getSafeCXXWriteTarget(LHS)) &&
        containsBorrow(LHS->getType()))
      refuse(S, Loc, Rule::AssigningReferencePointerViewIteratorThrough);
    const auto *ME =
        dyn_cast<MemberExpr>(lifetimes::getSafeCXXWriteTarget(LHS));
    const auto *F = ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
    // A reference field cannot be rebound: assigning one writes through it.
    if (F &&
        lifetimes::isSafeCXXViewClass(
            dyn_cast<CXXRecordDecl>(F->getParent())) &&
        !F->getType()->isReferenceType() && containsBorrow(F->getType()))
      refuse(S, Loc, Rule::ChangingWhatViewClassBorrows);
    checkViewElementAssign(LHS, Loc);
  }

  // A member of an allowed type, an operator, or a listed function. The
  // type of the object (not the class that declares the member, which may be
  // an internal base) decides.
  // A system header is trusted only as far as someone vouched for it: the
  // standard library (hardened libc++), a listed C function at global scope,
  // a class its author marked [[gsl::Owner]], [[gsl::Pointer]] or __unsafe,
  // or a declaration marked __unsafe. Being under -isystem is not enough: any
  // directory can be named there.
  static bool isVouchedLibraryDecl(const FunctionDecl *FD) {
    if (isInStd(FD) || isOwnerLibraryFunction(FD) ||
        lifetimes::isSafeCXXUnsafeDecl(FD) ||
        lifetimes::isSafeCXXLibraryFunction(FD))
      return true;
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
      return isSystemVouchedClass(MD->getParent()) ||
             lifetimes::isSafeCXXTrustedClass(MD->getParent());
    // At global scope only the C library: a function with C linkage, or one
    // of libc++'s numeric overloads of a C function (::abs(long)), numbers in
    // and out. Any header can declare a global 'get' or operator~.
    if (!FD->getDeclContext()->getRedeclContext()->isTranslationUnit())
      return false;
    if (FD->isExternC())
      return true;
    auto Number = [](QualType T) {
      return T->isArithmeticType() && !T->isEnumeralType();
    };
    return FD->getIdentifier() && isCNumericOverloadName(FD->getName()) &&
           Number(FD->getReturnType()) &&
           llvm::all_of(FD->parameters(), [&](const ParmVarDecl *P) {
             return Number(P->getType());
           });
  }

  // A std member whose call needs a note of its own: one called by name.
  // Constructors, destructors, conversions and operators keep their rules.
  static bool isNotedStdMember(const CXXMethodDecl *MD) {
    return MD->getIdentifier() &&
           !isa<CXXConstructorDecl, CXXDestructorDecl, CXXConversionDecl>(MD) &&
           isInStd(MD->getParent());
  }
  enum class StdMemberNote { None, Allowed, Banned };
  static StdMemberNote stdMemberNote(const CXXMethodDecl *MD) {
    if (const auto *A = MD->getAttr<SafeCXXMemberAttr>(); A && A->isImplicit())
      return A->getKind() == SafeCXXMemberAttr::Banned ? StdMemberNote::Banned
                                                       : StdMemberNote::Allowed;
    if (MD->hasAttr<SafeCXXEffectAttr>())
      return StdMemberNote::Allowed;
    return StdMemberNote::None;
  }

  // Why a member noted SafeCXXMember: banned is refused, and what to write
  // instead. The note decides; this only words the error.
  void banNotedMember(const CXXMethodDecl *MD, SourceLocation Loc) {
    StringRef R = stdRecordName(MD->getParent()), M = MD->getName();
    if (R == "jthread")
      refuse(S, Loc, Rule::DetachingThread);
    else if (R == "mutex" || R == "unique_lock")
      refuse(S, Loc, Rule::LockingUnlockingHand);
    // The operation's result becomes the new size unchecked (libc++ checks
    // it only in debug hardening), so a larger result reads past the buffer.
    else if (M == "resize_and_overwrite")
      refuse(S, Loc, Rule::ResizeAndOverwrite);
    // iword(-1) and pword(-1) index before the array: libc++ computes the
    // new size as index + 1, which wraps to 0, and never grows it.
    // The no-race promise holds only while the streams stay synchronized
    // with stdio.
    else if (M == "sync_with_stdio")
      ban(S, Rule::StdCinStdGetlineIntoNumber, Loc, "std::ios::sync_with_stdio",
          "reading std::cin from several threads is race-free only while the "
          "standard streams stay synchronized with stdio");
    else if (R == "locale")
      ban(S, Rule::GlobalStandardStream, Loc, ("'" + M + "'").str(),
          "it is not on the Safe C++ library list: it sets the default "
          "locale every thread reads, unlocked");
    else if (R == "ios_base")
      refuse(S, Loc, Rule::IosBaseIwordPword);
    // emplace and in_place construct a type the arguments do not show, and
    // target hands out a raw pointer to what is inside.
    else if (R == "function" || R == "any")
      ban(S, Rule::NotOnLibraryList, Loc, ("std::" + R + "::" + M).str(), "assign a value instead");
    else
      ban(S, Rule::NotOnLibraryList, Loc, ("'std::" + R + "::" + M + "'").str(),
          "it cannot be used safely; use another member");
  }

  bool isAllowedLibraryCall(const FunctionDecl *FD) {
    if (!isVouchedLibraryDecl(FD) && !usingOwnerOfCall())
      return false;
    // Its author vouches for exactly this function, as for an __unsafe
    // function in a checked file (or [[clang::trusted_interface]]).
    if (lifetimes::isSafeCXXUnsafeDecl(FD) ||
        lifetimes::isSafeCXXLibraryFunction(FD))
      return true;
    // std::ranges algorithms are objects (libc++: std::ranges::__sort with
    // an operator()); the algorithm's name decides. This comes before the
    // operator rule below, or every unlisted one (ranges::destroy) passes.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && MD->getOverloadedOperator() == OO_Call)
      for (const DeclContext *DC = MD->getParent()->getParent(); DC;
           DC = DC->getParent())
        if (const auto *NS = dyn_cast<NamespaceDecl>(DC);
            NS && NS->getIdentifier() && NS->getName() == "ranges" &&
            isInStd(NS)) {
          StringRef Alg = calledName(MD);
          // The iterator moves: their own rules check the iterator variable
          // and the bound (ranges::advance(it, bound), ranges::next(it, n,
          // bound)).
          return !Alg.empty() &&
                 (isAllowedLibraryFunctionName(Alg) ||
                  llvm::is_contained({"advance", "next", "prev", "distance"},
                                     Alg));
        }
    if (FD->isOverloadedOperator() || isa<CXXConversionDecl>(FD))
      return true;
    // "abc"sv, "abc"s, 10ms: a value built from a literal. Called by name,
    // operator""s(p, n) is given any pointer and length.
    if (FD->getDeclName().getNameKind() ==
        DeclarationName::CXXLiteralOperatorName)
      return isa_and_nonnull<UserDefinedLiteral>(CurCall);
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD)) {
      QualType Obj;
      if (const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(CurCall))
        Obj = MC->getObjectType();
      else if (const auto *CE = dyn_cast_or_null<CXXConstructExpr>(CurCall))
        Obj = CE->getType();
      // A static member (char_traits<char>::length) has no object.
      StringRef N = Obj.isNull() ? StringRef() : stdRecordName(Obj);
      if (Obj.isNull() || N.empty())
        N = stdRecordName(MD->getParent());
      // std::locale: build, copy, compare and name one, and imbue a stream
      // with it. locale::global sets the default every thread reads, unlocked.
      if (N == "locale")
        return isa<CXXConstructorDecl, CXXDestructorDecl>(MD) ||
               (MD->getIdentifier() &&
                (MD->getName() == "classic" || MD->getName() == "name"));
      if (N.empty())
        return true;
      if (!isAllowedStdType(N))
        return false;
      // A named member is callable only with a note that says what it does
      // (safecxx-std.apinotes): one with none is refused.
      return !isNotedStdMember(MD) ||
             stdMemberNote(MD) == StdMemberNote::Allowed;
    }
    if (isOwnerLibraryFunction(FD))
      return true;
    if (isInStd(FD) && calledName(FD) == "duration_cast")
      return isIntegerDurationCast(FD);
    return FD->getIdentifier() && isAllowedLibraryFunctionName(FD->getName());
  }

  // A directory iterator is an input range over an open directory: ++ reads
  // the next entry into the one *it refers to, and *it on the end iterator
  // is not checked. Only a range-for loop, which stops at the end and whose
  // variable is gone before the next ++, uses one.
  static bool isDirectoryIterator(StringRef N) {
    return N == "directory_iterator" || N == "recursive_directory_iterator";
  }
  void checkDirectoryIteratorUse(const FunctionDecl *FD,
                                 ArrayRef<const Expr *> Args,
                                 SourceLocation Loc) {
    const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
    bool Own = Ctor && isDirectoryIterator(stdRecordName(Ctor->getParent()));
    if (Own && !Ctor->isCopyOrMoveConstructor())
      return;
    bool Uses = Own || llvm::any_of(Args, [](const Expr *A) {
                  return isDirectoryIterator(stdRecordName(A->getType()));
                });
    if (const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(CurCall))
      Uses |= isDirectoryIterator(stdRecordName(MC->getObjectType()));
    if (Uses)
      refuse(S, Loc, Rule::UsingDirectoryIteratorRangeForRange);
  }

  // vector<jthread>::emplace_back(f), make_unique<jthread>(f), safe::join:
  // the thread is built inside the library, so its arguments are checked
  // here. Any callee, not only std: a trusted header's template that names
  // jthread among its template arguments says it builds a thread this way.
  void checkThreadPackArgs(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                           unsigned Shift) {
    const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
    if (!Pattern || !mentionsJThread(FD) ||
        llvm::none_of(Pattern->parameters(), [](const ParmVarDecl *P) {
          return P->isParameterPack();
        }))
      return;
    for (unsigned I = Shift; I < Args.size(); ++I) {
      QualType T = Args[I]->getType().getNonReferenceType();
      if (!T->isFunctionType() && !isSendType(T.getUnqualifiedType()))
        refuse(S, Args[I]->getBeginLoc(), Rule::ThreadGivenBorrow,
               {quoted(S, Args[I], "this argument")});
    }
  }

  // make_shared<C>(a), make_unique<C>(a), v.emplace_back(a): the library
  // builds C from the arguments where the borrow checker cannot see it. A
  // library class whose constructor may keep a borrow of its arguments (it
  // states no lifetimes) would then hold one nothing tracks, so it may only
  // be built so from no arguments.
  void checkLibraryClassForwarded(const FunctionDecl *FD,
                                  ArrayRef<const Expr *> Args, unsigned Shift,
                                  SourceLocation Loc) {
    const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
    if (Args.size() <= Shift || !Pattern ||
        llvm::none_of(Pattern->parameters(), [](const ParmVarDecl *P) {
          return P->isParameterPack();
        }))
      return;
    auto Check = [&](ArrayRef<TemplateArgument> TA) {
      for (const TemplateArgument &A : TA)
        if (A.getKind() == TemplateArgument::Type &&
            lifetimes::safeCXXLibraryCtorMayKeepBorrow(
                A.getAsType()->getAsCXXRecordDecl())) {
          refuse(S, Loc, Rule::BuildingLibraryClassMayKeepBorrow);
          return true;
        }
      return false;
    };
    if (const TemplateArgumentList *TA = FD->getTemplateSpecializationArgs();
        TA && Check(TA->asArray()))
      return;
    if (const auto *CTSD =
            dyn_cast<ClassTemplateSpecializationDecl>(FD->getDeclContext()))
      Check(CTSD->getTemplateArgs().asArray());
  }

  void checkArgs(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                 unsigned Shift, SourceLocation Loc) {
    checkDirectoryIteratorUse(FD, Args, Loc);
    checkThreadPackArgs(FD, Args, Shift);
    if (isInStd(FD))
      checkLibraryClassForwarded(FD, Args, Shift, Loc);
    checkFixedFormCall(FD, Args, Loc);
    if (isInStd(FD))
      checkLibraryPointerArgs(FD, Args, Shift);
    checkArgsRest(FD, Args, Shift, Loc);
  }

  // std::function and std::any erase the type they hold, so the borrow
  // checker cannot see a borrow inside one. Nothing that holds a borrow may
  // go in; then they own what they hold, like a vector.
  void checkErasedStore(const FunctionDecl *FD, ArrayRef<const Expr *> Args) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    StringRef R = MD ? stdRecordName(MD->getParent()) : StringRef();
    // A call passes its arguments to what the function already holds; it
    // stores none of them.
    if ((R != "function" && R != "any") ||
        MD->getOverloadedOperator() == OO_Call)
      return;
    for (const Expr *A : Args) {
      QualType T = A->getType().getNonReferenceType().getUnqualifiedType();
      if (stdRecordName(T) == "in_place_type_t")
        refuse(S, A->getBeginLoc(), Rule::StdInPlaceType);
      if (stdRecordName(T) == R)
        continue;
      if (A->getType()->isPointerType() && !T->isFunctionPointerType())
        continue; // checked as a raw pointer elsewhere
      if (containsBorrow(T))
        ban(S, Rule::BuildingLibraryClassMayKeepBorrow, A->getBeginLoc(),
            ("a std::" + R + " holding a reference, view, iterator or a "
                         "lambda that borrows").str().c_str(),
            "it hides the borrow from the checker; capture or store by "
            "value");
    }
  }

  // Arguments the library keeps, owns or builds from, which its own checks
  // cannot see.
  // pair<string, string>{"a", "b"}, optional<string>{"a"}, v.emplace_back("a"),
  // m.try_emplace(k, "b"): a string literal that is the only argument for
  // one std::string element, which copies it. Two arguments for one element
  // would be string(first, last) over two unrelated arrays.
  static bool isLiteralForStringElement(const FunctionDecl *FD,
                                        ArrayRef<const Expr *> Args,
                                        unsigned I, unsigned Shift) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    const auto *CTSD = MD ? dyn_cast<ClassTemplateSpecializationDecl>(
                                MD->getParent())
                          : nullptr;
    if (!CTSD || !isa<StringLiteral>(Args[I]->IgnoreParenImpCasts()))
      return false;
    StringRef R = stdRecordName(CTSD);
    StringRef Name = calledName(FD);
    unsigned N = Args.size() - Shift, Pos = I - Shift;
    bool Sequence = R == "vector" || R == "deque" || R == "list";
    std::optional<unsigned> Elt;
    if (isa<CXXConstructorDecl>(MD)) {
      if (R == "pair" && N == 2)
        Elt = Pos;
      else if (R == "optional" && N == 1)
        Elt = 0;
    } else if (Sequence && (Name == "emplace_back" || Name == "emplace_front") &&
               N == 1) {
      Elt = 0;
    } else if (Sequence && Name == "emplace" && N == 2 && Pos == 1) {
      Elt = 0;
    } else if ((R == "map" || R == "unordered_map") && Name == "try_emplace" &&
               N == 2 && Pos == 1) {
      Elt = 1;
    }
    ArrayRef<TemplateArgument> TA = CTSD->getTemplateArgs().asArray();
    return Elt && *Elt < TA.size() &&
           TA[*Elt].getKind() == TemplateArgument::Type &&
           stdRecordName(TA[*Elt].getAsType()) == "basic_string";
  }

  void checkLibraryPointerArgs(const FunctionDecl *FD,
                               ArrayRef<const Expr *> Args, unsigned Shift) {
    // A thread is given only what it owns: its function and arguments are
    // copied or moved into it, so they cannot hold a borrow (a reference,
    // this, a view) or a shared object other threads can change.
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
        Ctor && stdRecordName(Ctor->getParent()) == "jthread" &&
        !Ctor->isCopyOrMoveConstructor())
      for (const Expr *A : Args) {
        QualType T = A->getType().getNonReferenceType();
        if (T->isFunctionType())
          continue;
        if (!isSendType(T.getUnqualifiedType()))
          refuse(S, A->getBeginLoc(), Rule::ThreadGivenBorrow,
                 {quoted(S, A, "this argument")});
      }
    checkErasedStore(FD, Args);
    // A held lock is only waited on: std::move or swap would let it unlock
    // in the middle of a monitor method.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        !MD || !isConditionVariable(MD->getParent()))
      for (const Expr *A : Args)
        if (stdRecordName(A->getType().getNonReferenceType()) ==
                "unique_lock" &&
            !isa<CXXConstructorDecl>(FD))
          refuse(S, A->getBeginLoc(), Rule::MovingSwappingPassingLock);
    // shared_ptr<const T> made from a shared_ptr<T>: any copy of the mutable
    // owner (a named one, id(sp), shared_ptr<T>(sp), a moved copy) still
    // writes what the const one lets threads share. Only a fresh
    // make_shared result has no other owner.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD)) {
      StringRef R = stdRecordName(MD->getParent());
      const auto *Dst =
          dyn_cast<ClassTemplateSpecializationDecl>(MD->getParent());
      if ((R == "shared_ptr" || R == "weak_ptr") && Dst &&
          Dst->getTemplateArgs().size() &&
          Dst->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
          Dst->getTemplateArgs()[0].getAsType().isConstQualified())
        for (const Expr *A : Args.drop_front(Shift)) {
          StringRef AN = stdRecordName(A->getType().getNonReferenceType());
          const auto *Src = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
              A->getType().getNonReferenceType()->getAsCXXRecordDecl());
          if ((AN == "shared_ptr" || AN == "weak_ptr") && Src &&
              Src->getTemplateArgs().size() &&
              Src->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
              !Src->getTemplateArgs()[0].getAsType().isConstQualified() &&
              !isFreshMakeShared(A))
            refuse(S, A->getBeginLoc(), Rule::ConstViewStdSharedPtrHasMutable);
        }
    }
    const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
    // emplace_back, make_unique, optional(in_place, ...): the library
    // forwards a pack to a constructor the rules here never see, so a pointer
    // and a length, or two iterators, would build from anything.
    if (Pattern) {
      unsigned Pack = Pattern->getNumParams();
      for (unsigned I = 0; I < Pattern->getNumParams(); ++I)
        if (Pattern->getParamDecl(I)->isParameterPack()) {
          Pack = I;
          break;
        }
      // std::format and std::print take their pack as format arguments, not
      // constructor arguments: a C string there is read up to its NUL during
      // the call, as printf's %s reads it.
      bool FormatPack =
          !isa<CXXMethodDecl>(FD) && isInStd(FD) && FD->getIdentifier() &&
          llvm::is_contained(
              {StringRef("format"), StringRef("print"), StringRef("println")},
              FD->getName());
      for (unsigned I = Shift + Pack; I < Args.size(); ++I) {
        QualType T = Args[I]->getType();
        if (FormatPack && isTerminatedString(Args[I]))
          continue;
        if (isLiteralForStringElement(FD, Args, I, Shift))
          continue;
        if (T->isArrayType() || T->isPointerType() ||
            lifetimes::isLibraryIteratorType(T))
          refuse(S, Args[I]->getBeginLoc(), Rule::ForwardedToConstructor,
                 {quoted(S, Args[I], "this argument")});
      }
    }
    // c_str() and literals are C strings for the string and stream types
    // only; anything else would keep, own or step back from the pointer
    // (unique_ptr frees it, a shared_ptr alias outlives it,
    // reverse_iterator reads before it).
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD)) {
      StringRef R = stdRecordName(MD->getParent());
      // Exceptions copy their message.
      bool CString = R == "basic_string" || R == "basic_string_view" ||
                     R.contains("stream") || R == "char_traits" ||
                     R.ends_with("_error") || R.ends_with("exception") ||
                     R == "invalid_argument" || R == "out_of_range" ||
                     // A path copies a C string; an array is checked below.
                     R == "path" ||
                     // Its constructor is consteval: the argument is a
                     // constant expression, so a literal in static storage.
                     R == "basic_format_string";
      if (!CString)
        for (unsigned I = Shift; I < Args.size(); ++I) {
          QualType T = Args[I]->getType();
          if (isLiteralForStringElement(FD, Args, I, Shift))
            continue;
          // p.reset() passes the library's default, a null pointer().
          if (isa<CXXDefaultArgExpr>(Args[I]) ||
              Args[I]->isNullPointerConstant(S.Context,
                                             Expr::NPC_ValueDependentIsNotNull))
            continue;
          // A memory resource is not an array: checkPmrResourceArg allows
          // only the default ones, which live as long as the program.
          if (T->isPointerType() &&
              stdRecordName(T->getPointeeType()) == "memory_resource")
            continue;
          // span's constructor from a reference to an array takes the bound
          // from the array's type, so the span covers exactly the array.
          if (R == "span" && isa<CXXConstructorDecl>(MD) &&
              S.Context.getAsConstantArrayType(T) &&
              I - Shift < MD->getNumParams() &&
              MD->getParamDecl(I - Shift)->getType()->isLValueReferenceType() &&
              S.Context.getAsConstantArrayType(
                  MD->getParamDecl(I - Shift)->getType()->getPointeeType()))
            continue;
          if ((T->isPointerType() && !T->isFunctionPointerType()) ||
              T->isArrayType())
            ban(S, Rule::UncheckedRawPointer, Args[I]->getBeginLoc(),
                R.starts_with("__")
                    ? "a raw pointer or C array handed to a std library call"
                    : ("a raw pointer handed to std::" + R.str()).c_str(),
                !(T->isArrayType() ? S.Context.getAsArrayType(T)
                                         ->getElementType()
                                   : T->getPointeeType())
                        ->isAnyCharacterType()
                    ? "use std::array or std::span"
                : !isa<StringLiteral>(Args[I]->IgnoreParenImpCasts())
                    ? "only std::string, std::string_view and streams take "
                      "a C string; copy it into a std::string"
                : R.contains("map") || R.contains("set")
                    ? "wrap the literal: std::string(\"key\"), or "
                      "std::string_view(\"key\") for a map or set with "
                      "std::less<>"
                : lifetimes::hasLibraryLifetimeFields(MD->getParent())
                    ? "wrap the literal: std::string_view(\"...\")"
                    : "wrap the literal: std::string(\"...\")");
        }
    }
    // A path reads a char array up to its terminator, whatever its bound.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && stdRecordName(MD->getParent()) == "path")
      for (unsigned I = Shift; I < Args.size(); ++I)
        if (Args[I]->getType()->isArrayType() && !isTerminatedArray(Args[I]))
          ban(S, Rule::UncheckedRawPointer, Args[I]->getBeginLoc(),
              "a char array that may lack a terminator handed to std::filesystem::path",
              "pass a string literal or a std::string");
    // A stream built on a stream buffer checked code chose would point at
    // it. safecxx-std.apinotes counts the streams as owning only because
    // nothing can point them at anything (rdbuf, tie and the rest are banned
    // there); this refuses the constructors the notes cannot name.
    if (const auto *CD = dyn_cast<CXXConstructorDecl>(FD)) {
      StringRef N = stdRecordName(CD->getParent());
      if ((N == "basic_ios" || N == "basic_istream" || N == "basic_ostream" ||
           N == "basic_iostream") &&
          llvm::any_of(CD->parameters(), [](const ParmVarDecl *P) {
            return P->getType()->isPointerType();
          }))
        ban(S, Rule::BuildingLibraryClassMayKeepBorrow, Args.empty() ? FD->getLocation() : Args[0]->getBeginLoc(),
            "a stream built on a stream buffer",
            "use a std::ifstream, std::ofstream or std::stringstream, which "
            "owns its buffer");
    }
    // std::inserter(v, pos) inserts at a position nothing checks, and
    // v.end() as pos overlaps v itself: refused, like insert at an iterator.
    if (calledName(FD) == "inserter" ||
        (isa<CXXConstructorDecl>(FD) &&
         stdRecordName(cast<CXXConstructorDecl>(FD)->getParent()) ==
             "insert_iterator"))
      refuse(S, Args.empty() ? FD->getLocation() : Args[0]->getBeginLoc(), Rule::StdInserter);
  }

  // A library function outside std is checked by its signature only: what its
  // body does with a borrow is not seen, so a borrow it could keep or hand out
  // must be tied to an argument by [[clang::lifetimebound]] (or to the object,
  // for a method of an owner or view class), or the call is refused.
  void checkLibraryBorrows(const FunctionDecl *FD, SourceLocation Loc) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    const CXXRecordDecl *RD = MD ? MD->getParent() : nullptr;
    bool Instance = MD && MD->isInstance() &&
                    !isa<CXXConstructorDecl, CXXDestructorDecl>(MD) &&
                    !MD->isCopyAssignmentOperator() &&
                    !MD->isMoveAssignmentOperator();
    auto Bound = [](const ParmVarDecl *P) {
      return lifetimes::paramIsLifetimeBound(*P);
    };
    QualType R = FD->getReturnType();
    // A view of an object nobody changes (an error_code's category) may be
    // tied to no argument: the static it then points at is never written.
    if ((R->isReferenceType() || containsBorrow(R)) &&
        !(!R->isReferenceType() && lifetimes::isSafeCXXImmutableView(R)) &&
        !(MD &&
          (MD->isCopyAssignmentOperator() || MD->isMoveAssignmentOperator())) &&
        !llvm::any_of(FD->parameters(), Bound) &&
        !(Instance && (lifetimes::implicitObjectParamIsLifetimeBound(FD) ||
                       isSystemVouchedClass(RD))))
      refuse(S, Loc, Rule::LibraryFunctionReturnsReferenceViewTied);
    if (!Instance || MD->isConst())
      return;
    for (const ParmVarDecl *P : FD->parameters()) {
      QualType T = P->getType();
      if (isSystemViewClass(RD) &&
          (T->isReferenceType() || T->isPointerType() || containsBorrow(T))) {
        refuse(S, Loc, Rule::MethodGslPointerClassTakesReference);
        return;
      }
      T = T.getNonReferenceType();
      if (lifetimes::isSafeCXXLibraryClass(RD) && !Bound(P) &&
          (T->isPointerType() || containsBorrow(T))) {
        refuse(S, Loc, Rule::MethodLibraryClassTakesViewPointer);
        return;
      }
      if (lifetimes::isSafeCXXSystemOwnerClass(RD) && !Bound(P) &&
          (T->isPointerType() || containsBorrow(T))) {
        refuse(S, Loc, Rule::MethodGslOwnerClassTakesView);
        return;
      }
    }
  }

  // A function of our own may store views through a span or iterator of
  // views it is given, and the caller adds what the call's other arguments
  // borrow to the elements (the out-parameter rule). It can add them only to
  // a container it can name: the container's variable converted to a span
  // (f(v)), or a span parameter passed on, whose elements are the caller's.
  // A span or iterator variable of our own is a second name for the
  // elements, as v[i] = t through it would be.
  void checkViewChannelArgsToOwnCode(const FunctionDecl *FD,
                                     ArrayRef<const Expr *> Args,
                                     unsigned Shift) {
    if (isInStd(FD))
      return;
    for (unsigned I = Shift; I < Args.size(); ++I) {
      if (!isMutableViewChannel(Args[I]->getType()))
        continue;
      const Expr *A = Args[I];
      while (true) {
        A = A->IgnoreParens();
        if (const auto *ICE = dyn_cast<ImplicitCastExpr>(A)) {
          A = ICE->getSubExpr();
          continue;
        }
        if (const auto *E = dyn_cast<MaterializeTemporaryExpr>(A)) {
          A = E->getSubExpr();
          continue;
        }
        if (const auto *E = dyn_cast<CXXBindTemporaryExpr>(A)) {
          A = E->getSubExpr();
          continue;
        }
        if (const auto *E = dyn_cast<CXXFunctionalCastExpr>(A)) {
          A = E->getSubExpr();
          continue;
        }
        if (const auto *E = dyn_cast<CXXConstructExpr>(A);
            E && E->getNumArgs() == 1) {
          A = E->getArg(0);
          continue;
        }
        break;
      }
      const auto *DRE = dyn_cast<DeclRefExpr>(A);
      if ((A->isGLValue() && lifetimes::isSafeCXXViewContainer(A->getType())) ||
          (DRE && isa<ParmVarDecl>(DRE->getDecl())))
        continue;
      refuse(S, Args[I]->getBeginLoc(), Rule::HandingSpanIteratorCanWriteViews);
    }
  }

  // Two std::pmr containers that trade elements or storage must be on one
  // resource: a swap, splice or merge of unequal allocators is undefined
  // (Pmr.lean's swap rule). The checker must see both built on the same
  // local arena, or both on the default resource (pmrResourceOf). A swap
  // through iterators (iter_swap, swap_ranges) names no container, so it is
  // refused on std::pmr elements.
  // An aggregate built from a list: each std::pmr field not marked
  // [[clang::lifetime]] must be built on the default resource.
  void checkPmrFieldInits(QualType T, ArrayRef<Expr *> Inits) {
    const auto *RD = T->getAsCXXRecordDecl();
    if (!RD || RD->isUnion() || !RD->hasDefinition())
      return;
    unsigned I = RD->getNumBases();
    for (const FieldDecl *F : RD->fields()) {
      if (F->isUnnamedBitField())
        continue;
      if (I >= Inits.size())
        break;
      if (lifetimes::isSafeCXXPmrDefaultField(F) && !isPmrDefaultExpr(Inits[I]))
        refuse(S, Inits[I]->getBeginLoc(), Rule::PmrFieldNotDefault);
      ++I;
    }
  }

  void checkPmrSameResource(const FunctionDecl *FD,
                            ArrayRef<const Expr *> Args, SourceLocation Loc) {
    if (!lifetimes::isInStd(FD))
      return;
    StringRef N = FD->getIdentifier() ? FD->getName() : StringRef();
    // std::ranges::swap is a function object in namespace __swap.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && MD->getOverloadedOperator() == OO_Call)
      for (const DeclContext *DC = MD->getParent(); DC; DC = DC->getParent())
        if (const auto *NS = dyn_cast<NamespaceDecl>(DC);
            NS && NS->getIdentifier() && NS->getName().contains("swap")) {
          N = NS->getName().contains("iter_swap") ? "iter_swap" : "swap";
          break;
        }
    auto ElemOf = [](QualType T) -> QualType {
      T = T.getNonReferenceType();
      if (T->isPointerType())
        return T->getPointeeType();
      if (const auto *RD = T->getAsCXXRecordDecl())
        for (const CXXMethodDecl *M : RD->methods())
          if (M->getOverloadedOperator() == OO_Star && M->getNumParams() == 0)
            return M->getReturnType().getNonReferenceType();
      return {};
    };
    if (N == "iter_swap" || N == "swap_ranges") {
      for (const Expr *A : Args)
        if (QualType E = ElemOf(A->getType()); !E.isNull() && isPmrContainer(E)) {
          refuse(S, Loc, Rule::PmrResourcesMayDiffer);
          return;
        }
      return;
    }
    if (N != "swap" && N != "splice" && N != "merge")
      return;
    llvm::SmallVector<const Expr *, 2> Cs;
    // A member call's object: Args may leave it out.
    if (const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(CurCall);
        MC && MC->getMethodDecl() == FD && MC->getImplicitObjectArgument() &&
        !llvm::is_contained(Args, MC->getImplicitObjectArgument()) &&
        isPmrContainer(MC->getImplicitObjectArgument()->getType()))
      Cs.push_back(MC->getImplicitObjectArgument());
    for (const Expr *A : Args)
      if (isPmrContainer(A->getType()))
        Cs.push_back(A);
    if (Cs.size() < 2)
      return;
    const void *R = pmrResourceOf(Cs[0]);
    for (const Expr *C : Cs)
      if (!R || pmrResourceOf(C) != R) {
        refuse(S, Loc, Rule::PmrResourcesMayDiffer);
        return;
      }
  }

  // A library class with lifetime fields (std::pair of a view) has a contract
  // only for one value per field. A copy or move of its own type carries every
  // field over; any other way in (a pair of other types, piecewise) has none.
  void checkLibraryLifetimeFields(const FunctionDecl *FD, SourceLocation Loc) {
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (!MD || !lifetimes::hasLibraryLifetimeFields(MD->getParent()))
      return;
    bool Bound = true;
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(MD))
      Bound = Ctor->isDefaultConstructor() || Ctor->isCopyOrMoveConstructor() ||
              lifetimes::getLifetimeContract(Ctor).has_value();
    else if (MD->getOverloadedOperator() == OO_Equal)
      Bound = S.Context.hasSameUnqualifiedType(
          MD->getParamDecl(0)->getType().getNonReferenceType(),
          S.Context.getCanonicalTagType(MD->getParent()));
    if (!Bound)
      refuse(S, Loc, Rule::LibraryLifetimeFieldsUnbound,
             {nameOf(MD->getParent())});
  }

  // A parameter the callee may store borrows in must be given the caller's own
  // variable: the lifetime checker adds what goes in to the origin the argument
  // names, and 'c ? v : w', a cast or a comma names one of its own.
  void checkCaptureTargets(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                           unsigned Shift) {
    if (isInStd(FD))
      return;
    for (unsigned I = Shift; I < Args.size(); ++I) {
      if (I - Shift >= FD->getNumParams())
        return;
      const ParmVarDecl *P = FD->getParamDecl(I - Shift);
      QualType T = P->getType();
      if (!T->isReferenceType() || !lifetimes::isCaptureByTarget(FD, P) ||
          lifetimes::isSafeCXXPmrOnlyBorrow(T.getNonReferenceType()))
        continue;
      const Expr *A = lifetimes::ignoreStdReferenceCasts(Args[I]);
      bool Named = isTrustedClass(T.getNonReferenceType()->getAsCXXRecordDecl())
                       ? namesTrustedObject(A)
                       : namesContainerVariable(A);
      if (!Named)
        refuse(S, Args[I]->getBeginLoc(), Rule::CaptureTargetNotVariable,
               {nameOf(P)});
    }
  }

  void checkArgsRest(const FunctionDecl *FD, ArrayRef<const Expr *> Args,
                     unsigned Shift, SourceLocation Loc) {
    checkCaptureTargets(FD, Args, Shift);
    checkLibraryLifetimeFields(FD, Loc);
    checkViewContainerTargets(FD, Args, Shift);
    checkViewChannelArgs(FD, Args, Shift);
    checkViewChannelArgsToOwnCode(FD, Args, Shift);
    using lifetimes::LibraryParamRole;
    const llvm::SmallVector<lifetimes::LibraryParam, 8> Roles =
        lifetimes::getLibraryParamRoles(FD);
    auto RoleOf = [&](unsigned I) {
      return I >= Shift && I - Shift < Roles.size() ? Roles[I - Shift]
                                                    : lifetimes::LibraryParam();
    };
    checkTrustedElementCallbacks(FD, Args, Shift, RoleOf);
    for (unsigned I = 0; I < Args.size(); ++I) {
      const Expr *Arg = Args[I];
      const ParmVarDecl *P = I >= Shift && I - Shift < FD->getNumParams()
                                 ? FD->getParamDecl(I - Shift)
                                 : nullptr;
      if (const auto *LE = dyn_cast<LambdaExpr>(Arg->IgnoreImplicit()))
        if (callsArgumentSynchronously(FD) || (P && P->hasAttr<NoEscapeAttr>())) {
          AllowedLambdas.insert(LE);
          if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
              MD && MD->getParent()->getIdentifier() &&
              isConditionVariable(MD->getParent()))
            CVPredicates.insert(LE);
          else if (callsArgumentSynchronously(FD))
            AlgorithmLambdas.insert(LE);
        }
    }
    if (isa<CXXDestructorDecl>(FD) &&
        isa_and_nonnull<CXXMemberCallExpr>(CurCall))
      refuse(S, Loc, Rule::CallingDestructorHand);
    // A builtin (__builtin_memcpy, __builtin_clz) is declared where it is
    // first called, so it looks like checked code; it is a library function,
    // and only the listed ones are allowed. Safe C++ compiles a false
    // __builtin_assume and a reached __builtin_unreachable to a trap.
    if (FD->getBuiltinID() && !isTrusted(S, FD->getLocation())) {
      if (!FD->getIdentifier() ||
          !(isAllowedLibraryFunctionName(FD->getName()) ||
            FD->getName() == "__builtin_assume" ||
            FD->getName() == "__builtin_unreachable"))
        refuse(S, Loc, Rule::NotOnLibraryList,
               {"'" + FD->getNameAsString() + "'",
                "use std::countl_zero, std::popcount or a container instead"});
      return;
    }
    // The allocator's own constructor is checked where the container takes
    // the allocator, once. Every call: a user function's memory_resource*
    // parameter is lent only what a library one is.
    if (!(isa<CXXConstructorDecl>(FD) &&
          stdRecordName(cast<CXXConstructorDecl>(FD)->getParent()) ==
              "polymorphic_allocator"))
      for (const Expr *A : Args)
        checkPmrResourceArg(S, A, PmrArenaAddrs);
    checkPmrSameResource(FD, Args, Loc);
    // A by-value std::pmr parameter may be kept in a field, which is on the
    // default resource; one marked lifetimebound is followed instead.
    if (!isTrusted(S, FD->getLocation()))
      for (unsigned I = Shift; I < Args.size() && I - Shift < FD->getNumParams();
           ++I) {
        const ParmVarDecl *P = FD->getParamDecl(I - Shift);
        if (!P->getType()->isReferenceType() && !P->hasAttr<LifetimeBoundAttr>() &&
            lifetimes::isSafeCXXPmrOnlyBorrow(P->getType()) &&
            !isPmrDefaultExpr(Args[I]))
          refuse(S, Args[I]->getBeginLoc(), Rule::PmrFieldNotDefault);
      }
    if (!isTrusted(S, FD->getLocation()))
      return;
    // A parallel algorithm (std::for_each(std::execution::par, ...)) runs its
    // callable on several threads at once, so a lambda that writes what it
    // captured races. The thread rules never see these threads.
    for (const Expr *A : Args)
      if (isExecutionPolicy(A->getType())) {
        refuse(S, A->getBeginLoc(), Rule::ExecutionPolicy);
        return;
      }
    // std::bind copies its arguments into an object the checker cannot see
    // into, and it shares its name with the listed POSIX bind. A lambda says
    // the same with captures the checker follows.
    if (FD->getIdentifier() && isInStd(FD) &&
        llvm::is_contained({"bind", "bind_front", "bind_back"},
                           FD->getName())) {
      ban(S, Rule::NotOnLibraryList, Loc, ("std::" + FD->getName()).str(),
          "use a lambda instead, e.g. [x](auto y) { return f(x, y); }");
      return;
    }
    // Refused once already, by checkUnsafeBufferUsageCallee.
    if (hasUnsafeBufferUsage(FD))
      return;
    if (!isAllowedLibraryCall(FD)) {
      if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
          MD && isNotedStdMember(MD)) {
        StringRef R = stdRecordName(MD->getParent());
        if (stdMemberNote(MD) == StdMemberNote::Banned) {
          banNotedMember(MD, Loc);
          return;
        }
        if (stdMemberNote(MD) == StdMemberNote::None && !R.empty() &&
            isAllowedStdType(R)) {
          S.Diag(Loc, diag::err_safe_cxx_unannotated_member)
              << ("std::" + R + "::" + MD->getName()).str()
              << safeCXXCode(Rule::NotOnLibraryList);
          return;
        }
      }
      // A constructor has no identifier: name it by its class.
      const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
      const NamedDecl *Named = Ctor ? cast<NamedDecl>(Ctor->getParent()) : FD;
      if (Named->getIdentifier() &&
          llvm::is_contained({"shared_lock", "shared_mutex", "lock_shared",
                              "shared_timed_mutex"},
                             Named->getName())) {
        ban(S, Rule::ReaderLock, Loc, ("'" + FD->getNameAsString() + "'").c_str(),
            "a method holding a reader lock could still write what other "
            "readers read; use safe::synchronized<T> from <safe/synchronized.hpp> "
            "(or safe::guarded<T>)");
        return;
      }
      // std::ranges::destroy is an object with an operator(): name the
      // algorithm, not the operator.
      std::string Name = FD->getNameAsString();
      if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
          MD && MD->getOverloadedOperator() == OO_Call &&
          !calledName(MD).empty())
        Name = calledName(MD).str();
      refuse(S, Loc, Rule::NotOnLibraryList, {"'" + Name + "'", ""});
      return;
    }
    if (isInStd(FD) && FD->getIdentifier() && FD->getName() == "bit_cast" &&
        (!isEveryBitPatternType(FD->getReturnType()) ||
         llvm::any_of(Args, [](const Expr *A) {
           return !isEveryBitPatternType(A->getType());
         })))
      ban(S, Rule::BitCastTypePointers, Loc,
          "std::bit_cast to or from a type other than integers, std::byte, "
          "float, double or arrays of them",
          "bool, enums and pointers have bit patterns that are not values, "
          "and other types may have padding");
    // std::as_bytes reads the elements' bytes: every byte must be part of the
    // value (no padding, which is indeterminate) and the value must not be a
    // pointer. Not as_writable_bytes: it could write an invalid bool, enum or
    // pointer.
    if (isInStd(FD) && FD->getIdentifier() && FD->getName() == "as_bytes")
      if (const TemplateArgumentList *TA =
              FD->getTemplateSpecializationArgs();
          TA && TA->size() && TA->get(0).getKind() == TemplateArgument::Type) {
        QualType E = TA->get(0).getAsType().getCanonicalType();
        QualType U = E.getUnqualifiedType();
        bool StdByte = U->isEnumeralType() &&
                       U->getAsTagDecl()->isInStdNamespace() &&
                       U->getAsTagDecl()->getName() == "byte";
        bool Plain = !U->isEnumeralType() && !U->isBooleanType() &&
                     S.Context.hasUniqueObjectRepresentations(U) &&
                     !containsAnyPointer(U);
        if (!E.isConstQualified() || !(StdByte || Plain))
          refuse(S, Loc, Rule::StdAsBytesSpanNotConstElements);
      }
    // A trusted owner class of our own hands out raw pointers as iterators
    // (T* begin()), and any method of it may return end() or spare capacity.
    // A range-for over it is fine: its begin() and end() calls are implicit
    // and never reach here, and the loop stops at end().
    // safe::result's operator-> (before C++23) points at its value, as
    // std::optional's does: the null check refuses it on a result that may
    // hold an error, and the class traps on one at run time. Only as r->m:
    // r.operator->() called by name hands checked code the pointer itself.
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (FD->getReturnType()->isPointerType() &&
        !FD->getReturnType()->isFunctionPointerType() &&
        !(MD && MD->getOverloadedOperator() == OO_Arrow &&
          isSafeStdClass(MD->getParent(), "result") &&
          isa_and_nonnull<CXXOperatorCallExpr>(CurCall))) {
      if (MD && (lifetimes::isSafeCXXSystemOwnerClass(MD->getParent()) ||
                 usingOwnerOfCall()))
        refuse(S, Loc, Rule::RawPointerGslOwnerClassS);
      else if (MD && isSystemViewClass(MD->getParent()))
        refuse(S, Loc, Rule::RawPointerGslPointerClassS);
      // Any other library function outside std (one marked __unsafe, a
      // method of an __unsafe class, an unmarked one) vouches for nothing
      // about how far its pointer reaches.
      else if (!isInStd(FD) && !isListedCFunction(FD))
        refuse(S, Loc, Rule::RawPointerLibraryFunction);
    }
    if (!isInStd(FD) && !isListedCFunction(FD))
      checkLibraryBorrows(FD, Loc);
    // A pointer from data(), begin() or end() has no bounds the library or
    // the checker can see: end() is one past the last element and data() of
    // an empty container may point at spare capacity.
    if (FD->getReturnType()->isPointerType() && !calledName(FD).empty() &&
        isInStd(FD)) {
      StringRef N = calledName(FD);
      const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      bool StringData = MD && stdRecordName(MD->getParent()) == "basic_string";
      if (!StringData && !SizedBufferData.contains(CurCall) &&
          (N == "data" || N == "cdata" || N == "begin" || N == "end" ||
           N == "cbegin" || N == "cend" || N == "rbegin" || N == "rend"))
        refuse(S, Loc, Rule::RawPointerDataBeginEnd);
    }
    // A view built from iterators trusts them to be a range of one container;
    // one built from an initializer_list outlives the list's array.
    if (isa<CXXConstructorDecl>(FD)) {
      StringRef N = stdRecordName(cast<CXXConstructorDecl>(FD)->getParent());
      if ((N == "span" || N == "basic_string_view") &&
          llvm::any_of(Args, [](const Expr *A) {
            return lifetimes::isLibraryIteratorType(A->getType()) ||
                   stdRecordName(A->getType()) == "initializer_list";
          }))
        refuse(S, Loc, Rule::BuildingViewIteratorsInitializerList);
    }
    // Code given a string_view& or iterator& can make the caller's variable
    // borrow something else. In the library only swap, exchange and
    // iter_swap do that (algorithms take a range by R&& but never reassign it).
    StringRef Called = calledName(FD);
    bool Reassigns =
        !isInStd(FD) || Called == "swap" || Called == "exchange" ||
        Called == "iter_swap" ||
        // advance(it, bound) can leave it at the bound of
        // another container; advance(it, n) only moves it.
        (Called == "advance" &&
         llvm::any_of(Args.drop_front(Shift + 1), [](const Expr *A) {
           return lifetimes::isLibraryIteratorType(A->getType());
         }));
    if (Reassigns)
      for (unsigned I = Shift; I < Args.size(); ++I)
        if (I - Shift < FD->getNumParams() &&
            isMutableBorrowRef(FD->getParamDecl(I - Shift)->getType()) &&
            // swap(o, p) of two containers of views: each gains the
            // other's borrows.
            (!isInStd(FD) ||
             !lifetimes::isSafeCXXViewContainer(FD->getParamDecl(I - Shift)
                                                    ->getType()
                                                    .getNonReferenceType()))) {
          refuse(S, Args[I]->getBeginLoc(), Rule::ViewPassedToBeChanged,
                 {quoted(S, Args[I], "this argument")});
          break;
        }
    // At exit, handlers run while statics are being destroyed.
    if (FD->getIdentifier() &&
        (FD->getName() == "atexit" || FD->getName() == "at_quick_exit"))
      refuse(S, Loc, Rule::RegisteringExitHandler);
    // valarray's slice, gslice, mask and index selectors are not
    // bounds-checked.
    if (auto OC = lifetimes::getSafeCXXCall(CurCall);
        OC && OC->getOperator() == OO_Subscript && OC->getNumArgs() == 2 &&
        stdRecordName(OC->getArg(0)->getType()) == "valarray" &&
        !OC->getArg(1)->getType()->isIntegralOrEnumerationType())
      refuse(S, Loc, Rule::ValarraySliceMaskIndexArray);
    // Library algorithms unwrap iterators to raw pointers, so a range must be
    // one the compiler can see is whole and in order: X.begin(), X.end() on
    // one variable. A second range given by its start alone (std::equal with
    // three iterators) is read for the length of the first.
    {
      for (unsigned I = 0; I < Args.size(); ++I) {
        lifetimes::LibraryParam First = RoleOf(I);
        if (First.Role != LibraryParamRole::RangeBegin)
          continue;
        int Last = -1;
        for (unsigned J = 0; J < Args.size(); ++J)
          if (RoleOf(J).Role == LibraryParamRole::RangeEnd &&
              RoleOf(J).Range == First.Range)
            Last = J;
        if (Last < 0) {
          if (First.Range > 0) {
            refuse(S, Args[I]->getBeginLoc(), Rule::AlgorithmReadsSecondRangeGivenOnly);
            break;
          }
          continue;
        }
        StringRef BN, EN;
        const ValueDecl *B = rangeEndOf(Args[I], BN);
        const ValueDecl *E = rangeEndOf(Args[Last], EN);
        bool Whole = B && B == E &&
                     ((BN == "begin" && EN == "end") ||
                      (BN == "cbegin" && EN == "cend") ||
                      (BN == "rbegin" && EN == "rend") ||
                      (BN == "crbegin" && EN == "crend"));
        if (!Whole) {
          refuse(S, Args[I]->getBeginLoc(), Rule::IteratorRangeNotXBeginX);
          break;
        }
      }
    }
    // A library algorithm trusts a range's begin() and end() to be one
    // range. std::move and friends never call begin().
    if (isInStd(FD) && !isStdUtilityThatIgnoresRanges(FD))
      for (unsigned I = 0; I < Args.size(); ++I)
        if (const auto *RD =
                Args[I]->getType().getNonReferenceType()->getAsCXXRecordDecl();
            RD && !RD->isLambda() && stdRecordName(RD).empty() &&
            RD->hasDefinition()) {
          SmallVector<const FunctionDecl *, 4> Callees =
              rangeAccessCallees(S, RD, Args[I]->getBeginLoc());
          if (!Callees.empty() && !rangeOfOneContainer(RD, Callees)) {
            banSplitRange(S, Args[I]->getBeginLoc());
            break;
          }
        }
    // The format decides what printf reads; only a literal can be checked.
    if (FD->getIdentifier()) {
      StringRef FN = FD->getName();
      int Fmt = (FN == "printf" || FN == "vprintf")                        ? 0
                : (FN == "fprintf" || FN == "vfprintf" || FN == "dprintf") ? 1
                                                                           : -1;
      if (Fmt >= 0 && (unsigned)Fmt < Args.size() &&
          !isa<StringLiteral>(Args[Fmt]->IgnoreParenImpCasts()))
        ban(S, Rule::FormatString, Args[Fmt]->getBeginLoc(),
            "a printf format that is not a literal",
            "write the format as a string literal and pass text with %s");
    }
    // Library members found unsafe or unusable by the API generator:
    //  - vector/deque insert(pos, count, value): a huge count overflows the
    //    size computation and writes past the buffer;
    //  - std::string members taking a position iterator are compiled into the
    //    libc++ library without bounded iterators, so they do not link.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && MD->getIdentifier()) {
      StringRef R = stdRecordName(MD->getParent()), M = MD->getName();
      // libc++'s hardening checks erase's position but not insert's or
      // emplace's, so one past end() writes past the elements. A position
      // made here, from begin()/end() or ranges::next clamped to end(),
      // cannot be.
      if (R == "vector" && (M == "insert" || M == "emplace") &&
          MD->getNumParams() >= 1 &&
          lifetimes::isLibraryIteratorType(MD->getParamDecl(0)->getType()) &&
          Shift < Args.size()) {
        const Expr *P = Args[Shift];
        while (true) {
          P = P->IgnoreParenImpCasts();
          if (const auto *M2 = dyn_cast<MaterializeTemporaryExpr>(P))
            P = M2->getSubExpr();
          else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(P))
            P = B->getSubExpr();
          else if (const auto *CE = dyn_cast<CXXConstructExpr>(P);
                   CE && CE->getNumArgs() == 1)
            P = CE->getArg(0);
          else
            break;
        }
        bool Made = false;
        if (const auto *MC = dyn_cast<CXXMemberCallExpr>(P))
          if (const auto *Callee = MC->getMethodDecl();
              Callee && Callee->getIdentifier()) {
            StringRef C = Callee->getName();
            Made = C == "begin" || C == "end" || C == "cbegin" || C == "cend";
          }
        if (const auto *CE = dyn_cast<CallExpr>(P);
            !Made && CE && CE->getDirectCallee() &&
            isInStd(CE->getDirectCallee()) &&
            calledName(CE->getDirectCallee()) == "next" &&
            CE->getNumArgs() == 3 + (isa<CXXOperatorCallExpr>(CE) ? 1 : 0))
          Made = true;
        if (!Made)
          refuse(S, Args[Shift]->getBeginLoc(), Rule::InsertEmplacePositionNotBeginEnd);
      }
      if ((R == "vector" || R == "deque") && M == "insert" &&
          MD->getNumParams() == 3 &&
          MD->getParamDecl(1)->getType()->isIntegerType())
        refuse(S, Loc, Rule::InsertCount);
      if (R == "basic_string" &&
          llvm::any_of(MD->parameters(),
                       [](const ParmVarDecl *P) {
                         return lifetimes::isLibraryIteratorType(P->getType());
                       }) &&
          !MD->getPrimaryTemplate() && !MD->isTemplated())
        refuse(S, Loc, Rule::StdStringMemberTakingIteratorPosition);
    }
    // A library function may hand a callable the same object twice
    // (nth_element compares an element with itself) or project one element
    // twice: a comparator, predicate or operation of two parameters, or a
    // projection, cannot take them by writable reference.
    QualType Elem = isInStd(FD) ? libraryElementType(Args) : QualType();
    // The library calls a callable it is given with no checked call site,
    // so the contract for a library-callable function is checked here and
    // in its body (lifetimes::isSafeCXXLibraryCallable). Two parts are
    // checked here:
    // - its result may not borrow from what it is given where the library
    //   assigns the result over an argument (acc = op(acc, x) in
    //   std::accumulate, *it = f(*it) in an in-place std::transform). A
    //   reference to a scalar is only copied; elsewhere the result goes to a
    //   separate output or back to the caller (a projection, std::visit).
    // - a callable the library may change between calls (a mutable lambda,
    //   a non-const operator()) may not keep a borrow in its own state if
    //   what one call stores may be freed before the next: a parameter taken
    //   by value dies with the call, and an element the callable or the
    //   algorithm writes may reallocate what it owns.
    StringRef AlgName = isInStd(FD) ? calledName(FD) : StringRef();
    static const llvm::StringSet<> AssignsResult = {"accumulate",
                                                    "reduce",
                                                    "fold_left",
                                                    "fold_left_first",
                                                    "fold_right",
                                                    "fold_right_last",
                                                    "inner_product",
                                                    "transform_reduce",
                                                    "partial_sum",
                                                    "inclusive_scan",
                                                    "exclusive_scan",
                                                    "transform_inclusive_scan",
                                                    "transform_exclusive_scan",
                                                    "adjacent_difference"};
    bool AccOnly = AlgName == "accumulate" || AlgName == "fold_left" ||
                   AlgName == "fold_left_first" || AlgName == "inner_product";
    bool ResultOverArg =
        AssignsResult.contains(AlgName) ||
        (AlgName == "transform" &&
         lifetimes::isInPlaceTransform(FD, Args.drop_front(Shift)));
    // Algorithms that change no element and no argument between calls.
    static const llvm::StringSet<> KeepsElements = {"for_each",
                                                    "for_each_n",
                                                    "find_if",
                                                    "find_if_not",
                                                    "count_if",
                                                    "any_of",
                                                    "all_of",
                                                    "none_of",
                                                    "is_sorted",
                                                    "is_sorted_until",
                                                    "max_element",
                                                    "min_element",
                                                    "minmax_element",
                                                    "adjacent_find",
                                                    "equal",
                                                    "mismatch",
                                                    "max",
                                                    "min",
                                                    "minmax",
                                                    "clamp",
                                                    "lower_bound",
                                                    "upper_bound",
                                                    "binary_search",
                                                    "equal_range",
                                                    "is_partitioned",
                                                    "partition_point",
                                                    "includes",
                                                    "lexicographical_compare",
                                                    "find_end",
                                                    "find_first_of",
                                                    "search",
                                                    "search_n",
                                                    "is_heap",
                                                    "is_heap_until",
                                                    "is_permutation",
                                                    "copy_if",
                                                    "remove_copy_if",
                                                    "replace_copy_if",
                                                    "unique_copy",
                                                    "merge",
                                                    "set_union",
                                                    "set_intersection",
                                                    "set_difference",
                                                    "set_symmetric_difference"};
    bool ChangesElements =
        !KeepsElements.contains(AlgName) &&
        !(AlgName == "transform" &&
          !lifetimes::isInPlaceTransform(FD, Args.drop_front(Shift)));
    // A value that owns memory a borrow may point into (a std::string, a
    // Node), as opposed to a scalar or a view, whose targets stay put when
    // the view is copied or dies. A deduced type is judged by Elem.
    auto Owns = [&](QualType T) {
      T = T.getNonReferenceType();
      if (T->isDependentType() || T->isUndeducedType()) {
        if (Elem.isNull())
          return true;
        T = Elem.getNonReferenceType();
      }
      return T->isRecordType() && !lifetimes::isPointerLikeType(T);
    };
    auto CheckContract = [&](unsigned I, const CXXRecordDecl *RD,
                             ArrayRef<const FunctionDecl *> Ops,
                             const FunctionProtoType *FPT,
                             const FunctionDecl *Fn) {
      auto BorrowingResult = [](QualType R) {
        if (R->isReferenceType()) {
          QualType P = R.getNonReferenceType();
          return !P->isScalarType() || P->isPointerType();
        }
        return !R->isDependentType() && !R->isUndeducedType() &&
               containsBorrow(R);
      };
      // accumulate and fold_left assign op(acc, x) to acc only: a result that
      // cannot borrow acc (taken by value, or not among the parameters the
      // result borrows, [[clang::lifetimebound]] written or inferred) is
      // copied from x, a different object.
      auto MayBorrowAcc = [&](const FunctionDecl *Op) {
        if (!Op || !AccOnly || Op->getNumParams() == 0)
          return true;
        const ParmVarDecl *Acc = Op->getParamDecl(0);
        if (!Acc->getType()->isReferenceType() &&
            !lifetimes::isPointerLikeType(Acc->getType()) &&
            !Acc->getType()->isDependentType())
          return false;
        Op = Op->getMostRecentDecl();
        bool Any = llvm::any_of(Op->parameters(), [](const ParmVarDecl *P) {
          return P->hasAttr<LifetimeBoundAttr>();
        });
        return !Any || Op->getParamDecl(0)->hasAttr<LifetimeBoundAttr>();
      };
      bool Borrows =
          FPT && BorrowingResult(FPT->getReturnType()) && MayBorrowAcc(Fn);
      for (const FunctionDecl *Op : Ops)
        Borrows |= BorrowingResult(Op->getReturnType()) && MayBorrowAcc(Op);
      if (Borrows && ResultOverArg &&
          RoleOf(I).Role != LibraryParamRole::Projection)
        refuse(S, Args[I]->getBeginLoc(), Rule::CallableReturningReferenceViewHandedLibrary);
      bool Changes = llvm::any_of(Ops, [](const FunctionDecl *Op) {
        const auto *MD = dyn_cast<CXXMethodDecl>(Op);
        return MD && MD->isInstance() && !MD->isConst();
      });
      if (!RD || !Changes || !RD->getDefinition() ||
          llvm::none_of(RD->getDefinition()->fields(), [](const FieldDecl *F) {
            return !F->getType()->isReferenceType() &&
                   containsBorrow(F->getType());
          }))
        return;
      bool Dangles = llvm::any_of(Ops, [&](const FunctionDecl *Op) {
        return llvm::any_of(Op->parameters(), [&](const ParmVarDecl *P) {
          QualType T = P->getType();
          if (const auto *PE = T->getAs<PackExpansionType>())
            T = PE->getPattern();
          // A callable that writes its argument may free what it stored a
          // view of, even through a view taken by value.
          if (isWritableParamType(T, Elem))
            return true;
          return Owns(T) && (!T->isReferenceType() || ChangesElements);
        });
      });
      if (Dangles)
        refuse(S, Args[I]->getBeginLoc(), Rule::MutableCallableHoldingViewIteratorHanded);
    };
    if (isInStd(FD))
      for (unsigned I = Shift; I < Args.size(); ++I) {
        bool Proj = RoleOf(I).Role == LibraryParamRole::Projection;
        QualType T = Args[I]->getType().getNonReferenceType();
        llvm::SmallVector<const FunctionDecl *, 2> Ops;
        if (const auto *RD = T->getAsCXXRecordDecl(); RD && !isInStd(RD)) {
          callOperators(RD, Ops);
          CheckContract(I, RD, Ops, nullptr, nullptr);
        } else if (const auto *FPT =
                       T->isFunctionPointerType()
                           ? T->getPointeeType()->getAs<FunctionProtoType>()
                           : T->getAs<FunctionProtoType>()) {
          CheckContract(I, nullptr, {}, FPT, calledFunction(Args[I]));
          bool Bad = false;
          for (QualType PT : FPT->param_types())
            Bad |= isWritableParamType(PT, Elem);
          // Two arguments, one writable: core rule 6 (checkRule6Call).
          if (Bad && Proj)
            refuse(S, Args[I]->getBeginLoc(), Rule::FunctionTakingWritableReferencesHandedLibrary);
          continue;
        }
        // Two arguments, one writable: core rule 6 (checkRule6Call). What
        // is left here is a projection, called on one object at a time.
        for (const FunctionDecl *Op : Ops)
          if (Proj &&
              llvm::any_of(Op->parameters(), [&](const ParmVarDecl *P) {
                return isWritableParamType(P->getType(), Elem);
              })) {
            ban(S, Rule::FunctionTakingWritableReferencesHandedLibrary, Args[I]->getBeginLoc(),
                "a projection taking a writable reference",
                "the library may pass the same object twice (nth_element "
                "compares an element with itself); take views as views of "
                "const (std::span<const T>) and other parameters by value or "
                "const reference");
            break;
          }
      }
    // remove_if and unique copy each kept element over an earlier one and
    // leave the old copy behind, so a container of views that can write
    // memory-owning elements holds one view twice (erase_if then drops the
    // copies, but the predicate has run meanwhile).
    if ((isInStd(FD) && !isa<CXXMethodDecl>(FD)) ||
        (isa<CXXMethodDecl>(FD) &&
         cast<CXXMethodDecl>(FD)->getOverloadedOperator() == OO_Call &&
         isInStd(cast<CXXMethodDecl>(FD)->getParent()))) {
      StringRef N = calledName(FD);
      if (N == "remove" || N == "remove_if" || N == "unique" || N == "erase" ||
          N == "erase_if")
        for (unsigned I = Shift; I < Args.size(); ++I) {
          QualType V = lifetimes::getSafeCXXViewSource(
              Args[I]->getType().getNonReferenceType());
          if (V.isNull() || !lifetimes::isSafeCXXWritableOwningView(V))
            continue;
          refuse(S, Args[I]->getBeginLoc(), Rule::RemovingElementsContainerViewsCanWrite);
          break;
        }
    }
    // Library algorithms write through a raw pointer taken from the output
    // iterator, unchecked: only an iterator that grows its container (or
    // writes to a stream) cannot run past the end.
    // An in-place transform writes each result over the element it read,
    // inside the input range.
    if (isInStd(FD) &&
        !lifetimes::isInPlaceTransform(FD, Args.drop_front(Shift)))
      for (unsigned I = Shift; I < Args.size(); ++I) {
        if (RoleOf(I).Role != LibraryParamRole::Output ||
            !lifetimes::isLibraryIteratorType(Args[I]->getType()) ||
            isGrowingIterator(stdRecordName(Args[I]->getType())))
          continue;
        refuse(S, Args[I]->getBeginLoc(), Rule::AlgorithmWritingThroughPlainOutputIterator);
        break;
      }
    // unique_ptr<B> deletes through B: B needs a virtual destructor to hold a
    // D (shared_ptr keeps the real deleter, so it is fine).
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && stdRecordName(MD->getParent()) == "unique_ptr" &&
        (isa<CXXConstructorDecl>(MD) ||
         MD->getOverloadedOperator() == OO_Equal))
      for (const Expr *A : Args) {
        const auto *From = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
            A->getType().getNonReferenceType()->getAsCXXRecordDecl());
        const auto *To =
            dyn_cast<ClassTemplateSpecializationDecl>(MD->getParent());
        if (!From || !To || stdRecordName(From) != "unique_ptr" ||
            From->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
          continue;
        const auto *FT =
            From->getTemplateArgs()[0].getAsType()->getAsCXXRecordDecl();
        const auto *TT =
            To->getTemplateArgs()[0].getAsType()->getAsCXXRecordDecl();
        if (FT && TT && FT->getCanonicalDecl() != TT->getCanonicalDecl() &&
            (!TT->getDestructor() || !TT->getDestructor()->isVirtual()))
          refuse(S, A->getBeginLoc(), Rule::UniquePtrBaseClassWithoutVirtualDestructor);
      }
    // A reference_wrapper is a reference the checker cannot follow through
    // std::invoke, std::bind or a container.
    if (isInStd(FD) && FD->getIdentifier() &&
        (FD->getName() == "ref" || FD->getName() == "cref"))
      refuse(S, Loc, Rule::StdRefStdCref);
    // These keep their argument in a type that does not show it.
    if (isInStd(FD) && FD->getIdentifier() &&
        (FD->getName() == "make_exception_ptr" ||
         FD->getName() == "throw_with_nested") &&
        llvm::any_of(
            Args, [](const Expr *A) { return containsBorrow(A->getType()); }))
      refuse(S, Loc, Rule::StoringReferencePointerViewIteratorException);
    // A map, set, list or deque iterator is checked by nothing, so it may be
    // compared, copied and assigned, but not handed to anything else (an
    // end() given to erase, a reversed range given to an algorithm).
    {
      bool Compare = false;
      if (FD->getOverloadedOperator() == OO_EqualEqual ||
          FD->getOverloadedOperator() == OO_ExclaimEqual ||
          FD->getOverloadedOperator() == OO_Equal)
        Compare = true;
      if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD))
        if (Ctor->isCopyOrMoveConstructor())
          Compare = true;
      if (!Compare)
        for (unsigned I = 0; I < Args.size(); ++I)
          if (isUncheckedStdIterator(Args[I]->getType()) &&
              !(I == 0 && Shift == 1 &&
                isa_and_nonnull<CXXOperatorCallExpr>(CurCall))) {
            refuse(S, Args[I]->getBeginLoc(), Rule::PassingMapSetListDequeIterator);
            break;
          }
    }
    // Iterators that do not check bounds may not be dereferenced or moved by
    // hand; a range-for loop over the container is fine.
    if (auto OC = lifetimes::getSafeCXXCall(CurCall);
        OC && OC->getNumArgs() > 0 &&
        isUncheckedStdIterator(OC->getArg(0)->getType())) {
      switch (OC->getOperator()) {
      case OO_Star:
      case OO_Arrow:
      case OO_PlusPlus:
      case OO_MinusMinus:
      case OO_Plus:
      case OO_Minus:
      case OO_PlusEqual:
      case OO_MinusEqual:
      case OO_Subscript:
        refuse(S, Loc, Rule::UsingMapSetListDequeIterator);
        break;
      default:
        break;
      }
    }
    if (isInStd(FD) && FD->getIdentifier() &&
        (FD->getName() == "next" || FD->getName() == "prev" ||
         FD->getName() == "advance") &&
        !Args.empty() && isUncheckedStdIterator(Args[0]->getType()))
      refuse(S, Loc, Rule::MovingMapSetListDequeIterator);
    if (auto OC = lifetimes::getSafeCXXCall(CurCall);
        OC && OC->getNumArgs() > 0) {
      // The smart pointer as written, not the base class that declares the
      // operator (libstdc++'s __shared_ptr_access).
      QualType Obj =
          OC->getArg(0)->IgnoreParenImpCasts()->getType().getNonReferenceType();
      StringRef N = stdRecordName(Obj);
      if ((N == "unique_ptr" || N == "shared_ptr") &&
          OC->getOperator() == OO_Subscript)
        refuse(S, Loc, Rule::IndexingSmartPointerArray);
      // operator-> is checked where its member is used (VisitMemberExpr).
      if (N == "shared_ptr" && OC->getOperator() == OO_Star)
        checkSharedAccess(Obj, Loc, OC->getArg(0), OC->Call);
      // operator-> is checked where its member is used (VisitMemberExpr).
      QualType Written = OC->getArg(0)->IgnoreParenImpCasts()->getType();
      if (N == "unique_ptr" && Written.isConstQualified() &&
          OC->getOperator() == OO_Star && !usedOnlyAsConst(OC->Call))
        checkConstOwnerAccess(Written, Loc);
    }
    if (const auto *MC = dyn_cast_or_null<CXXMemberCallExpr>(CurCall))
      if (const CXXMethodDecl *MD = MC->getMethodDecl();
          MD && MD->getIdentifier() && MD->getName() == "get") {
        QualType Written =
            MC->getImplicitObjectArgument()->IgnoreParenImpCasts()->getType();
        // As written: get() may be declared in a base (libstdc++'s
        // __shared_ptr).
        QualType Obj = Written->isPointerType() ? Written->getPointeeType()
                                                : Written.getNonReferenceType();
        if (stdRecordName(Obj) == "shared_ptr")
          checkSharedAccess(Obj, Loc);
        if (stdRecordName(Obj) == "unique_ptr" && Written.isConstQualified())
          checkConstOwnerAccess(Written, Loc);
      }
    // An unchecked library function trusts a raw pointer to be as long as it
    // needs. Only pointers that carry their own end are let through.
    // A length is a size_t-like parameter; an int (strtol's base) is not.
    // In std::string's members a size_type may be a position (find(s, pos));
    // any other size_type counts as a length.
    bool HasLength = false;
    for (unsigned P = 0; P < FD->getNumParams(); ++P) {
      QualType T = FD->getParamDecl(P)->getType();
      HasLength |= Roles[P].Role != LibraryParamRole::StringPosition &&
                   T->isIntegerType() &&
                   Ctx.getTypeSize(T) >= Ctx.getTypeSize(Ctx.getSizeType());
    }
    // "abc"sv: the compiler passes the literal and its own length.
    bool LiteralOp = isa_and_nonnull<UserDefinedLiteral>(CurCall);
    for (unsigned I = 0; I < Args.size(); ++I) {
      const Expr *Arg = Args[I];
      QualType T = Arg->getType();
      if (LiteralOp || I < Shift || !T->isPointerType() ||
          T->isFunctionPointerType())
        continue;
      if (isa<CXXDefaultArgExpr>(Arg))
        continue;
      // Not a buffer: checkPmrResourceArg allows only the default memory
      // resources, which live as long as the program.
      if (isInStd(FD) && stdRecordName(T->getPointeeType()) == "memory_resource")
        continue;
      // Null only where the library expects it: a C++ library function
      // (stol's optional index), an out-parameter a C function may skip
      // (strtol's endptr), or time(nullptr). strlen(nullptr) is a crash.
      if (Arg->isNullPointerConstant(Ctx, Expr::NPC_ValueDependentIsNotNull) &&
          (isInStd(FD) || T->getPointeeType()->isPointerType() ||
           (I >= Shift && I - Shift < FD->getNumParams() &&
            FD->getParamDecl(I - Shift)
                ->getType()
                ->getPointeeType()
                ->isPointerType()) ||
           (FD->getIdentifier() &&
            (FD->getName() == "time" || FD->getName() == "accept"))))
        continue;
      if (!HasLength && isTerminatedString(Arg))
        continue;
      if (isArrayPrefixView(FD, Args, I))
        continue;
      if (isStdStream(S, Arg))
        continue;
      if (isSizedBufferArg(FD, Args, I, Shift))
        continue;
      if (std::optional<std::pair<StringRef, StringRef>> R =
              posixReplacement(FD)) {
        refuse(S, Arg->getBeginLoc(), Rule::PosixRawPointer,
               {FD->getNameAsString(), R->first.str(), R->second.str()});
        continue;
      }
      // A std::string or string_view member takes a string_view wherever it
      // takes a literal, so name that rather than the buffer rule.
      const auto *SM = dyn_cast<CXXMethodDecl>(FD);
      bool StringMember =
          SM && isInStd(FD) && SM->getParent()->getIdentifier() &&
          SM->getParent()->getName().starts_with("basic_string");
      unsigned Hint =
          StringMember && isa<StringLiteral>(Arg->IgnoreParenImpCasts())
              ? 2
              : HasLength;
      // The plain name: printing FD gives its template arguments, including
      // libc++'s SFINAE ones (basic_string<0>).
      refuse(S, Arg->getBeginLoc(), Rule::UncheckedRawPointer,
             {FD->getNameAsString(), Hint == 0 ? "y" : "", Hint == 1 ? "y" : "",
              Hint == 2 ? "y" : ""});
    }
  }

  // Clang's Safe Buffers attribute: a library says this function does
  // unchecked buffer access (usually an old pointer-and-length API with a safe
  // replacement), or a library's API notes (UnsafeBufferUsage: true) keep it
  // from checked code. Only checked code is visited, so the library's own
  // templates still call it.
  static bool hasUnsafeBufferUsage(const FunctionDecl *FD) {
    if (!FD)
      return false;
    const FunctionDecl *Pattern = FD->getTemplateInstantiationPattern();
    return FD->getMostRecentDecl()->hasAttr<UnsafeBufferUsageAttr>() ||
           (Pattern && Pattern->hasAttr<UnsafeBufferUsageAttr>());
  }
  void checkUnsafeBufferUsageCallee(const FunctionDecl *FD, SourceLocation L) {
    if (!hasUnsafeBufferUsage(FD))
      return;
    // A constructor has no identifier: name it by its class.
    const NamedDecl *Named = FD;
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD))
      Named = Ctor->getParent();
    ban(S, Rule::UncheckedRawPointer, L,
        ("'" + Named->getNameAsString() +
         "', marked [[clang::unsafe_buffer_usage]],")
            .c_str(),
        "its author keeps it from checked code (unchecked buffer access, or "
        "API notes UnsafeBufferUsage); use the safe alternative it documents, "
        "or call it from an __unsafe function");
  }

  // A library algorithm hands back an iterator into a range argument
  // (std::ranges::find, lower_bound, max_element; std::begin). Where that
  // range's iterator is a raw pointer (std::initializer_list, a C array),
  // nothing checks it: a search that finds nothing returns end(), and *it
  // reads past the array. Bounded iterators (vector, string, array, span)
  // trap instead, and node containers' iterators are refused where used.
  // A result thrown away is harmless.
  void checkUncheckedIteratorResult(const CallExpr *CE, const FunctionDecl *FD,
                                    unsigned Shift) {
    if (!isInStd(FD) || HarmlessTemps.contains(CE))
      return;
    for (unsigned I = Shift; I < CE->getNumArgs(); ++I) {
      QualType It = rangeIteratorType(S.Context, CE->getArg(I)->getType());
      if (It.isNull() || !It->isPointerType() ||
          !resultHoldsType(CE->getType(), It))
        continue;
      refuse(S, CE->getBeginLoc(), Rule::IteratorResultLibraryAlgorithmOverRange);
      return;
    }
  }

  bool VisitCallExpr(CallExpr *CE) {
    checkUnsafeBufferUsageCallee(CE->getDirectCallee(), CE->getBeginLoc());
    checkRule6Call(CE);
    checkUnseenMultiBorrow(CE);
    noteStdinUse(CE);
    // An immediately called lambda cannot outlive its captures.
    if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(CE);
        OC && OC->getOperator() == OO_Call && OC->getNumArgs() > 0)
      if (const auto *LE =
              dyn_cast<LambdaExpr>(OC->getArg(0)->IgnoreImplicit()))
        AllowedLambdas.insert(LE);
    checkBorrowTemporary(CE);
    if (auto A = lifetimes::getAssignmentOperands(CE)) {
      if (!A->ThroughPointer)
        checkViewFieldAssign(A->Obj, CE->getExprLoc());
      // p->operator=(t) and operator=(t) in the class assign *p and *this.
      else if (lifetimes::isSafeCXXElementView(
                   A->Obj->getType()->getPointeeType()))
        refuse(S, CE->getExprLoc(), Rule::AssigningViewThroughReference);
    }
    if (auto OC = lifetimes::getSafeCXXCall(CE))
      checkStringSubscript(*OC);
    // The rules read a library operator's object as written (s[i], p->m); by
    // name through a pointer there is no object to read, so refuse rather
    // than guess.
    else if (lifetimes::isSafeCXXOperatorCallThroughPointer(CE) &&
             isInStd(CE->getDirectCallee()))
      refuse(S, CE->getBeginLoc(), Rule::CallingLibraryOperatorNameThroughPointer);
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD) {
      // A call through a function pointer or a member pointer is invisible
      // to the borrow checker: it cannot see what the result borrows or what
      // the call changes.
      const FunctionProtoType *FPT = nullptr;
      QualType CT = CE->getCallee()->getType();
      if (const auto *PT = CT->getAs<PointerType>())
        FPT = PT->getPointeeType()->getAs<FunctionProtoType>();
      else if (const auto *RT = CT->getAs<ReferenceType>())
        FPT = RT->getPointeeType()->getAs<FunctionProtoType>();
      else
        FPT = CT->getAs<FunctionProtoType>();
      if (!FPT && isa<CXXMemberCallExpr>(CE))
        refuse(S, CE->getBeginLoc(), Rule::CallThroughMemberFunctionPointer);
      // A reference to a number or enum is the one borrow such a call may
      // pass: the callee can neither keep it (no borrow comes back, no
      // mutable globals) nor change what holds it, since every other argument
      // is a borrow-free value or another such reference, and two of those
      // overlapping changes nothing a borrow depends on.
      else if (FPT && (containsBorrow(FPT->getReturnType()) ||
                       llvm::any_of(FPT->param_types(), [](QualType P) {
                         if (const auto *R = P->getAs<ReferenceType>()) {
                           QualType T = R->getPointeeType();
                           if (T->isArithmeticType() || T->isEnumeralType())
                             return false;
                         }
                         return containsBorrow(P);
                       })))
        refuse(S, CE->getBeginLoc(), Rule::CallThroughFunctionPointerPassesReturns);
      return true;
    }
    // for_each hands back its callable, and a fold hands back what the
    // operation last returned: an __unsafe functor or operation may have
    // kept a borrow of an element there (T6 a lets it), which the borrow
    // checker does not carry to the result.
    if (StringRef AlgName = lifetimes::getLibraryCallName(FD);
        isInStd(FD) &&
        (!isa<CXXMethodDecl>(FD) ||
         cast<CXXMethodDecl>(FD)->getOverloadedOperator() == OO_Call) &&
        llvm::is_contained({"for_each", "for_each_n", "accumulate", "reduce",
                            "transform_reduce", "inner_product", "fold_left",
                            "fold_right", "fold_left_first", "fold_right_last",
                            "fold_left_with_iter", "fold_left_first_with_iter"},
                           AlgName) &&
        holdsTrustedObject(CE->getType()))
      ban(S, Rule::FoldResultBorrows, CE->getBeginLoc(),
          "a result of " + AlgName.str() +
              " that holds an __unsafe class object",
          "keep the state in a variable the callable captures by reference");
    // The argv rules trust that main was called by the runtime, with argv
    // holding argc C strings.
    if (FD->isMain())
      refuse(S, CE->getBeginLoc(), Rule::CallingMain);
    if (isGetenv(FD) && !GetenvConds.contains(CE))
      refuse(S, CE->getBeginLoc(), Rule::StdGetenvIfConditionVariableUsed);
    // A fold hands back what the operation last returned, which may borrow
    // any element of the range or anything the operation captures; the
    // borrow checker carries only init to the result, so a result that can
    // hold a borrow is refused.
    if (StringRef Fold = lifetimes::getLibraryCallName(FD);
        isInStd(FD) &&
        (!isa<CXXMethodDecl>(FD) ||
         cast<CXXMethodDecl>(FD)->getOverloadedOperator() == OO_Call) &&
        llvm::is_contained(
            {"accumulate", "reduce", "transform_reduce", "inner_product",
             "fold_left", "fold_right", "fold_left_first", "fold_right_last",
             "fold_left_with_iter", "fold_left_first_with_iter", "partial_sum",
             "inclusive_scan", "exclusive_scan", "transform_inclusive_scan",
             "transform_exclusive_scan"},
            Fold) &&
        containsBorrow(CE->getType()))
      refuse(S, CE->getBeginLoc(), Rule::FoldResultBorrows,
             {"std::" + Fold.str()});
    unsigned Shift = 0;
    if (isa<CXXOperatorCallExpr>(CE))
      if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
          MD && MD->isImplicitObjectMemberFunction())
        Shift = 1;
    checkUncheckedIteratorResult(CE, FD, Shift);
    SmallVector<const Expr *, 4> Args(CE->arguments());
    CurCall = CE;
    checkTrustedTargets(CE, FD, Args);
    checkArgs(FD, Args, Shift, CE->getBeginLoc());
    if (const auto *MCE = dyn_cast<CXXMemberCallExpr>(CE))
      checkViewContainerObject(FD, MCE->getImplicitObjectArgument());
    CurCall = nullptr;
    return true;
  }
  bool VisitCXXConstructExpr(CXXConstructExpr *CE) {
    checkAliasUnsafeType(CE->getType(), CE->getBeginLoc(),
                         CE->getType().getAsString());
    // An inherited constructor is checked as the one it forwards to.
    const CXXConstructorDecl *Ctor =
        lifetimes::getSafeCXXTargetConstructor(CE->getConstructor());
    checkUnsafeBufferUsageCallee(Ctor, CE->getBeginLoc());
    if (!SeenConstructs.insert(CE).second)
      return true;
    if (checkArgvRange(CE))
      return true;
    if (!Ctor->isCopyOrMoveConstructor())
      checkBorrowTemporary(CE);
    SmallVector<const Expr *, 4> Args(CE->arguments());
    CurCall = CE;
    checkTrustedTargets(CE, Ctor, Args);
    checkArgs(Ctor, Args, 0, CE->getBeginLoc());
    CurCall = nullptr;
    return true;
  }
};

// Null smart pointers, empty optionals and std::expected holding an error, on
// local variables. A local
// becomes possibly null only through something visible (default
// construction, nullptr or nullopt, reset(), release()); a check (if (p),
// if (!p) return;, p != nullptr, o.has_value()) makes it non-null again on
// that path. Dereferencing one that may be null is an error. Everything else
// (parameters, fields, what a function returns) is taken as non-null here:
// the run-time null trap still stops those, so this check only moves the
// obvious mistakes to compile time, at no run-time cost. std::expected is the
// exception: it exists to come back from calls that may fail, so one from a
// call, std::unexpected or anything but a plain value may hold an error until
// checked (if (e), e.has_value()); e.value() stays allowed (it throws).
enum class SmartField { None, Nonnull, Nullable };
static SmartField smartRefParamKind(const Decl *D);
static const ParmVarDecl *paramForArg(const Stmt *Call, const Expr *Arg);

class NullChecker {
  Sema &S;
  AnalysisDeclContext &AC;
  llvm::DenseMap<const VarDecl *, unsigned> Index;
  SmallVector<const VarDecl *, 8> Vars;
  llvm::SmallPtrSet<const VarDecl *, 4> Reported;

  static bool isNullableType(QualType T) {
    StringRef N = stdRecordName(T);
    return N == "unique_ptr" || N == "shared_ptr" || N == "optional" ||
           N == "expected" || isSafeResult(T);
  }
  // safe::result is safe-cxx-std's std::expected<T, std::error_code> before
  // C++23, and safe::failure (what safe::fail returns) its std::unexpected.
  // From C++23 on they are aliases of the std types.
  static bool isSafeStdRecord(QualType T, StringRef Name) {
    return isSafeStdClass(T.getNonReferenceType()->getAsCXXRecordDecl(), Name);
  }
  static bool isSafeResult(QualType T) { return isSafeStdRecord(T, "result"); }
  static bool isExpectedType(QualType T) {
    return stdRecordName(T) == "expected" || isSafeResult(T);
  }
  static bool isUnexpectedType(QualType T) {
    StringRef N = stdRecordName(T);
    return N == "unexpected" || N == "unexpect_t" ||
           isSafeStdRecord(T, "failure");
  }
  static bool isExpected(const VarDecl *VD) {
    return isExpectedType(VD->getType());
  }
  // Whether an expression of std::expected type may hold an error.
  std::variant<bool, unsigned> classifyExpected(const Expr *E,
                                                const llvm::BitVector &St) {
    for (;;) {
      E = E->IgnoreParenImpCasts();
      if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
        E = M->getSubExpr();
      else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
        E = B->getSubExpr();
      else if (const auto *F = dyn_cast<CXXFunctionalCastExpr>(E))
        E = F->getSubExpr();
      else
        break;
    }
    if (const auto *CE = dyn_cast<CXXConstructExpr>(E)) {
      if (CE->getNumArgs() == 0)
        return false; // holds a value-initialized T
      const Expr *A = CE->getArg(0);
      if (isUnexpectedType(A->getType()))
        return true;
      if (isExpectedType(A->getType()))
        return classifyExpected(A, St);
      return false; // built from a value, or std::in_place
    }
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E))
      if (auto I = var(DRE))
        return *I < St.size() ? std::variant<bool, unsigned>(*I)
                              : std::variant<bool, unsigned>(true);
    return true; // a call's result, or anything else: may hold an error
  }
  // Whether an expression of std::optional type may be empty. Like
  // std::expected, an optional is how a function says it may have nothing to
  // give, so one that comes back from a call is empty until checked
  // (std::make_optional and a moved or copied local excepted). Parameters and
  // members stay trusted, as for smart pointers.
  std::variant<bool, unsigned> classifyOptional(const Expr *E,
                                                const llvm::BitVector &St) {
    for (;;) {
      E = E->IgnoreParenImpCasts();
      if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
        E = M->getSubExpr();
      else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
        E = B->getSubExpr();
      else if (const auto *F = dyn_cast<CXXFunctionalCastExpr>(E))
        E = F->getSubExpr();
      else
        break;
    }
    if (const auto *CE = dyn_cast<CXXConstructExpr>(E)) {
      if (CE->getNumArgs() == 0)
        return true;
      const Expr *A = CE->getArg(0);
      if (stdRecordName(A->getType()) == "optional")
        return classifyOptional(A, St);
      return stdRecordName(A->getType()) == "nullopt_t";
    }
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E)) {
      if (auto I = var(DRE))
        return *I < St.size() ? std::variant<bool, unsigned>(*I)
                              : std::variant<bool, unsigned>(true);
      return false;
    }
    if (const auto *CE = dyn_cast<CallExpr>(E)) {
      const FunctionDecl *FD = CE->getDirectCallee();
      if (FD && isInStd(FD) && FD->getIdentifier() && !isa<CXXMethodDecl>(FD)) {
        StringRef N = FD->getName();
        if (N == "make_optional")
          return false;
        // A moved-from optional still holds a (moved-from) value.
        if ((N == "move" || N == "forward") && CE->getNumArgs() == 1)
          return classifyOptional(CE->getArg(0), St);
      }
      return true;
    }
    if (const auto *CO = dyn_cast<AbstractConditionalOperator>(E)) {
      auto MayBeEmpty = [&](const Expr *Arm) {
        auto V = classifyOptional(Arm, St);
        if (const bool *B = std::get_if<bool>(&V))
          return *B;
        return bool(St[std::get<unsigned>(V)]);
      };
      return MayBeEmpty(CO->getTrueExpr()) || MayBeEmpty(CO->getFalseExpr());
    }
    return false;
  }
  std::optional<unsigned> var(const Expr *E) {
    const auto *DRE =
        dyn_cast_or_null<DeclRefExpr>(E ? E->IgnoreParenImpCasts() : nullptr);
    const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
    if (!VD || !VD->isLocalVarDecl() || VD->getType()->isReferenceType() ||
        !isNullableType(VD->getType()))
      return std::nullopt;
    auto [It, New] = Index.try_emplace(VD, Vars.size());
    if (New)
      Vars.push_back(VD);
    return It->second;
  }
  // What a value assigned or used to initialize gives: true if it may be
  // null, false if not, or the state of another tracked local.
  std::variant<bool, unsigned> classify(const Expr *E,
                                        const llvm::BitVector &St) {
    if (!E)
      return true;
    if (isExpectedType(E->getType()))
      return classifyExpected(E, St);
    if (isUnexpectedType(E->getType()))
      return true;
    if (stdRecordName(E->getType()) == "optional" &&
        !E->getType()->isReferenceType())
      return classifyOptional(E, St);
    E = E->IgnoreImplicit();
    // w.lock() is empty once the object is gone.
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E);
        MC && isStdMethod(MC->getMethodDecl(), "lock") &&
        stdRecordName(MC->getMethodDecl()->getParent()) == "weak_ptr")
      return true;
    // reset() is reset(pointer = nullptr).
    if (const auto *DA = dyn_cast<CXXDefaultArgExpr>(E))
      return classify(DA->getExpr(), St);
    if (const auto *CE = dyn_cast<CXXConstructExpr>(E)) {
      if (CE->getNumArgs() == 0)
        return true;
      return classify(CE->getArg(0), St);
    }
    if (isa<CXXNullPtrLiteralExpr, GNUNullExpr>(E))
      return true;
    // pointer(): a value-initialized pointer is null.
    if (isa<CXXScalarValueInitExpr, ImplicitValueInitExpr>(E) &&
        E->getType()->isPointerType())
      return true;
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts())) {
      if (DRE->getDecl()->getIdentifier() &&
          DRE->getDecl()->getName() == "nullopt")
        return true;
      if (auto I = var(DRE))
        return *I;
    }
    return false;
  }
  void set(llvm::BitVector &St, unsigned I, std::variant<bool, unsigned> V) {
    if (const bool *B = std::get_if<bool>(&V))
      St[I] = *B;
    else
      St[I] = St[std::get<unsigned>(V)];
  }
  void transfer(const CFGBlock &B, llvm::BitVector &St, bool Report) {
    for (const CFGElement &E : B) {
      auto CS = E.getAs<CFGStmt>();
      if (!CS)
        continue;
      const Stmt *St0 = CS->getStmt();
      if (const auto *DS = dyn_cast<DeclStmt>(St0)) {
        for (const Decl *D : DS->decls())
          if (const auto *VD = dyn_cast<VarDecl>(D);
              VD && VD->isLocalVarDecl() && isNullableType(VD->getType())) {
            auto [It, New] = Index.try_emplace(VD, Vars.size());
            if (New) {
              Vars.push_back(VD);
              St.resize(Vars.size());
            }
            set(St, It->second, classify(VD->getInit(), St));
          }
        continue;
      }
      if (auto OC = lifetimes::getSafeCXXCall(St0); OC && OC->getNumArgs() > 0)
        if (auto I = var(OC->getArg(0))) {
          if (*I >= St.size())
            St.resize(Vars.size());
          if (OC->getOperator() == OO_Equal && OC->getNumArgs() == 2)
            set(St, *I, classify(OC->getArg(1), St));
          else if ((OC->getOperator() == OO_Star ||
                    OC->getOperator() == OO_Arrow) &&
                   St[*I] && Report && Reported.insert(Vars[*I]).second) {
            std::string N = Vars[*I]->getName().str();
            std::string Hint =
                isExpected(Vars[*I])
                    ? "check it first (if (" + N + ")), or use " + N +
                          ".value(), which throws on an error"
                    : "check it first (if (" + N + ")), or give it a value";
            ban(S, Rule::MayBeNull, OC->getBeginLoc(),
                ("dereferencing '" + N +
                 (isExpected(Vars[*I]) ? "', which may hold an error here"
                                       : "', which may be null here"))
                    .c_str(),
                Hint.c_str());
          }
        }
      // A callee taking std::unique_ptr<T> _Nullable & may empty it.
      if (isa<CallExpr, CXXConstructExpr>(St0)) {
        auto Args = isa<CallExpr>(St0)
                        ? cast<CallExpr>(St0)->arguments()
                        : cast<CXXConstructExpr>(St0)->arguments();
        for (const Expr *A : Args)
          if (auto I = var(A); I && smartRefParamKind(paramForArg(St0, A)) ==
                                        SmartField::Nullable) {
            if (*I >= St.size())
              St.resize(Vars.size());
            St[*I] = true;
          }
      }
      // p.operator=(q) is p = q.
      if (const auto *MC = dyn_cast<CXXMemberCallExpr>(St0))
        if (auto A = lifetimes::getAssignmentOperands(MC);
            A && !A->ThroughPointer)
          if (auto I = var(A->Obj)) {
            if (*I >= St.size())
              St.resize(Vars.size());
            set(St, *I, classify(A->Src, St));
          }
      if (const auto *MC = dyn_cast<CXXMemberCallExpr>(St0))
        if (auto I = var(MC->getImplicitObjectArgument()))
          if (const CXXMethodDecl *MD = MC->getMethodDecl();
              MD && MD->getIdentifier()) {
            if (*I >= St.size())
              St.resize(Vars.size());
            StringRef N = MD->getName();
            if (N == "release" ||
                (N == "reset" && (MC->getNumArgs() == 0 ||
                                  classify(MC->getArg(0), St) ==
                                      std::variant<bool, unsigned>(true))))
              St[*I] = true;
            else if (N == "reset" || N == "emplace")
              St[*I] = false;
            else if (N == "swap")
              St[*I] = isExpected(Vars[*I]);
          }
    }
  }
  // The variable a branch condition tests, and whether its true branch means
  // non-null.
  std::optional<std::pair<unsigned, bool>> test(const Expr *C) {
    if (!C)
      return std::nullopt;
    C = C->IgnoreParenImpCasts();
    if (const auto *U = dyn_cast<UnaryOperator>(C);
        U && U->getOpcode() == UO_LNot) {
      if (auto T = test(U->getSubExpr()))
        return std::make_pair(T->first, !T->second);
      return std::nullopt;
    }
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(C)) {
      const CXXMethodDecl *MD = MC->getMethodDecl();
      if (MD && (isa<CXXConversionDecl>(MD) ||
                 (MD->getIdentifier() && MD->getName() == "has_value")))
        if (auto I = var(MC->getImplicitObjectArgument()))
          return std::make_pair(*I, true);
    }
    if (auto OC = lifetimes::getSafeCXXCall(C);
        OC && OC->getNumArgs() == 2 &&
        (OC->getOperator() == OO_EqualEqual ||
         OC->getOperator() == OO_ExclaimEqual)) {
      const Expr *A = OC->getArg(0), *B = OC->getArg(1);
      if (!var(A))
        std::swap(A, B);
      auto I = var(A);
      const Expr *BI = B->IgnoreImplicit();
      bool IsNull = isa<CXXNullPtrLiteralExpr>(BI->IgnoreParenImpCasts());
      if (const auto *D = dyn_cast<DeclRefExpr>(BI->IgnoreParenImpCasts());
          D && D->getDecl()->getIdentifier() &&
          D->getDecl()->getName() == "nullopt")
        IsNull = true;
      if (I && IsNull)
        return std::make_pair(*I, OC->getOperator() == OO_ExclaimEqual);
    }
    return std::nullopt;
  }

  // Whether block B computes E last, so its branch is on E's value.
  static bool evaluatesLast(const CFGBlock &B, const Expr *E) {
    for (auto It = B.rbegin(); It != B.rend(); ++It)
      if (auto CS = It->getAs<CFGStmt>()) {
        const auto *Last = dyn_cast<Expr>(CS->getStmt());
        return Last && Last->IgnoreParenImpCasts() == E->IgnoreParenImpCasts();
      }
    return false;
  }
  // What taking the Value edge of block B, which branches on C, says about
  // the tracked variables: (variable, non-null) pairs. On the edge where
  // every operand of || (false) or && (true) agrees, each operand's facts
  // hold, however the CFG splits the evaluation (a temporary in the
  // condition puts its destructor branch between the operands and the if).
  // On the other edge only the block that computed the right operand knows
  // it decided.
  void edgeFacts(const Expr *C, bool Value, const CFGBlock &B,
                 SmallVectorImpl<std::pair<unsigned, bool>> &Facts) {
    if (!C)
      return;
    C = C->IgnoreParenImpCasts();
    if (const auto *U = dyn_cast<UnaryOperator>(C);
        U && U->getOpcode() == UO_LNot)
      return edgeFacts(U->getSubExpr(), !Value, B, Facts);
    if (const auto *BO = dyn_cast<BinaryOperator>(C); BO && BO->isLogicalOp()) {
      if (Value == (BO->getOpcode() == BO_LAnd)) {
        edgeFacts(BO->getLHS(), Value, B, Facts);
        edgeFacts(BO->getRHS(), Value, B, Facts);
      } else if (evaluatesLast(B, BO->getRHS())) {
        edgeFacts(BO->getRHS(), Value, B, Facts);
      }
      return;
    }
    if (auto T = test(C))
      Facts.push_back({T->first, Value ? T->second : !T->second});
  }

public:
  NullChecker(Sema &S, AnalysisDeclContext &AC) : S(S), AC(AC) {}
  void run() {
    CFG *Cfg = AC.getCFG();
    if (!Cfg)
      return;
    // Collect the tracked locals first so every state has their size.
    for (const CFGBlock *B : *Cfg)
      for (const CFGElement &E : *B)
        if (auto CS = E.getAs<CFGStmt>())
          if (const auto *DS = dyn_cast<DeclStmt>(CS->getStmt()))
            for (const Decl *D : DS->decls())
              if (const auto *VD = dyn_cast<VarDecl>(D);
                  VD && VD->isLocalVarDecl() && isNullableType(VD->getType()))
                Index.try_emplace(VD, Vars.size()).second ? Vars.push_back(VD)
                                                          : void();
    if (Vars.empty())
      return;
    unsigned N = Vars.size();
    std::vector<llvm::BitVector> Out(Cfg->getNumBlockIDs(), llvm::BitVector(N));
    std::vector<bool> Seen(Cfg->getNumBlockIDs(), false);
    auto In = [&](const CFGBlock &B) {
      llvm::BitVector St(N);
      for (CFGBlock::const_pred_iterator P = B.pred_begin(); P != B.pred_end();
           ++P) {
        const CFGBlock *PB = *P;
        if (!PB || !Seen[PB->getBlockID()])
          continue;
        llvm::BitVector From = Out[PB->getBlockID()];
        // A tested variable is non-null on the branch that says so. A branch
        // on whether a temporary in the condition needs destroying names the
        // same condition but tests nothing about its value.
        if (PB->succ_size() == 2 &&
            !PB->getTerminator().isTemporaryDtorsBranch()) {
          bool TrueEdge = *PB->succ_begin() == &B;
          bool FalseEdge = *(PB->succ_begin() + 1) == &B;
          SmallVector<std::pair<unsigned, bool>, 2> Facts;
          if (TrueEdge != FalseEdge)
            edgeFacts(dyn_cast_or_null<Expr>(PB->getTerminatorCondition()),
                      TrueEdge, *PB, Facts);
          for (auto [I, NonNull] : Facts)
            if (I < N)
              From[I] = !NonNull;
        }
        St |= From;
      }
      return St;
    };
    ForwardDataflowWorklist WL(*Cfg, AC);
    for (const CFGBlock *B : *Cfg)
      WL.enqueueBlock(B);
    while (const CFGBlock *B = WL.dequeue()) {
      llvm::BitVector St = In(*B);
      transfer(*B, St, /*Report=*/false);
      St.resize(N);
      if (!Seen[B->getBlockID()] || St != Out[B->getBlockID()]) {
        Seen[B->getBlockID()] = true;
        Out[B->getBlockID()] = St;
        WL.enqueueSuccessors(B);
      }
    }
    for (const CFGBlock *B : *Cfg) {
      llvm::BitVector St = In(*B);
      transfer(*B, St, /*Report=*/true);
    }
  }
};

// Non-null smart pointer members (std2::box in P3390). A std::unique_ptr or
// std::shared_ptr field not declared _Nullable holds an object whenever code
// can reach it: every constructor fills it with a value known to be non-null,
// and nothing may empty it (reset(), release(), = nullptr, = {}, a move out, a
// swap or std::exchange with something that may be null, a non-const
// reference the holder could reset through). A _Nullable one must be checked
// before it is dereferenced, and a call that may change it (anything but a
// const method or a library function given no callback) forgets the check.
//
// The member is empty only in a moved-from object. Use after move stops reads
// of a moved-from local; moving out of anything else that holds such a member
// is refused, and the destructor, which runs on a moved-from object too,
// treats the members as possibly empty. (The defaulted assignment operators
// copy or move each member from a live source; hand-written ones are refused
// already.) A move constructor may move out of its source's members, and an
// &&-qualified method out of its own, since the caller has given the object
// up; the rest of that function may not use the object again.
//
// What counts as non-null: std::make_unique / make_shared, new, a call to a
// function whose return type is declared _Nonnull (its returns are checked),
// another non-null member, or a local, parameter or _Nullable member this
// function has checked. A _Nonnull smart pointer parameter is not trusted:
// std::make_unique<T>(args...) and function pointers call it from code that
// passes whatever it was given.
static bool isSmartPtrValueType(QualType T) {
  if (T.isNull() || T->isReferenceType())
    return false;
  StringRef N = stdRecordName(T);
  return N == "unique_ptr" || N == "shared_ptr";
}

static bool isDeclaredNullable(QualType T) {
  auto K = T.getNonReferenceType()->getNullability();
  return K && (*K == NullabilityKind::Nullable ||
               *K == NullabilityKind::NullableResult);
}

static bool isDeclaredNonnull(QualType T) {
  auto K = T.getNonReferenceType()->getNullability();
  return K && *K == NullabilityKind::NonNull;
}

static SmartField smartFieldKind(const Decl *D) {
  const auto *F = dyn_cast_or_null<FieldDecl>(D);
  if (!F || !isSmartPtrValueType(F->getType()))
    return SmartField::None;
  const RecordDecl *RD = F->getParent();
  // A lambda's captures are fields too; an __unsafe class vouches for itself.
  if (RD->isLambda() || isTrustedClass(dyn_cast<CXXRecordDecl>(RD)) ||
      F->getASTContext().getSourceManager().isInSystemHeader(F->getLocation()))
    return SmartField::None;
  return isDeclaredNullable(F->getType()) ? SmartField::Nullable
                                          : SmartField::Nonnull;
}

static bool isNonnullField(const Decl *D) {
  return smartFieldKind(D) == SmartField::Nonnull;
}

// A parameter that takes a std::unique_ptr or std::shared_ptr by non-const
// lvalue reference (std::unique_ptr<T> &p). Unless the smart pointer is
// declared _Nullable (std::unique_ptr<T> _Nullable &p), it holds an object
// on entry and must still hold one on return: the function may replace the
// object but not empty the pointer, as for a non-null member, so the caller
// may keep using its argument.
static SmartField smartRefParamKind(const Decl *D) {
  const auto *P = dyn_cast_or_null<ParmVarDecl>(D);
  if (!P || !P->getType()->isLValueReferenceType())
    return SmartField::None;
  QualType T = P->getType().getNonReferenceType();
  if (T.isConstQualified() || !isSmartPtrValueType(T.getUnqualifiedType()) ||
      P->getASTContext().getSourceManager().isInSystemHeader(P->getLocation()))
    return SmartField::None;
  return isDeclaredNullable(T) ? SmartField::Nullable : SmartField::Nonnull;
}

static bool isNonnullRefParam(const Decl *D) {
  return smartRefParamKind(D) == SmartField::Nonnull;
}

// The parameter a call binds Arg to, if Arg is one of its arguments (the
// object of an operator method is not).
static const ParmVarDecl *paramForArg(const Stmt *Call, const Expr *Arg) {
  const FunctionDecl *FD = nullptr;
  ArrayRef<const Expr *> Args;
  unsigned Shift = 0;
  if (const auto *CE = dyn_cast<CallExpr>(Call)) {
    FD = CE->getDirectCallee();
    Args = ArrayRef(CE->getArgs(), CE->getNumArgs());
    if (isa<CXXOperatorCallExpr>(CE) && isa_and_nonnull<CXXMethodDecl>(FD) &&
        cast<CXXMethodDecl>(FD)->isInstance())
      Shift = 1;
  } else if (const auto *CE = dyn_cast<CXXConstructExpr>(Call)) {
    FD = CE->getConstructor();
    Args = ArrayRef(CE->getArgs(), CE->getNumArgs());
  }
  if (!FD)
    return nullptr;
  for (unsigned I = Shift; I < Args.size(); ++I)
    if (Args[I] == Arg)
      return I - Shift < FD->getNumParams() ? FD->getParamDecl(I - Shift)
                                            : nullptr;
  return nullptr;
}

static std::string smartMaker(QualType T) {
  return stdRecordName(T) == "shared_ptr" ? "std::make_shared"
                                          : "std::make_unique";
}

// Whether a value of T holds a non-null smart pointer member that a move
// would leave empty: T's own fields and bases, and what std::optional, pair,
// tuple, array, variant and expected hold in place. A moved-from vector or
// map is empty, so its elements need no care.
static bool holdsNonnullMember(QualType T, unsigned Depth = 0) {
  if (T.isNull())
    return false;
  // Too deep to follow: assume it holds one.
  if (Depth > 8)
    return true;
  T = T.getNonReferenceType().getCanonicalType();
  while (const ArrayType *AT = T->getAsArrayTypeUnsafe())
    T = AT->getElementType().getCanonicalType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition())
    return false;
  if (isInStd(RD)) {
    StringRef N = stdRecordName(RD);
    if (N != "optional" && N != "pair" && N != "tuple" && N != "array" &&
        N != "variant" && N != "expected")
      return false;
    const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD);
    if (!CTSD)
      return false;
    for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
      if (A.getKind() == TemplateArgument::Type &&
          holdsNonnullMember(A.getAsType(), Depth + 1))
        return true;
      if (A.getKind() == TemplateArgument::Pack)
        for (const TemplateArgument &P : A.pack_elements())
          if (P.getKind() == TemplateArgument::Type &&
              holdsNonnullMember(P.getAsType(), Depth + 1))
            return true;
    }
    return false;
  }
  for (const FieldDecl *F : RD->fields())
    if (isNonnullField(F) || (!F->getType()->isReferenceType() &&
                              holdsNonnullMember(F->getType(), Depth + 1)))
      return true;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (holdsNonnullMember(B.getType(), Depth + 1))
      return true;
  return false;
}

// Whether FD's return type is declared _Nonnull on any declaration or on a
// method it overrides: callers trust it, so its returns are checked.
static bool returnsDeclaredNonnull(const FunctionDecl *FD, unsigned Depth = 0) {
  if (!FD || Depth > 8)
    return false;
  for (const FunctionDecl *R : FD->redecls())
    if (isDeclaredNonnull(R->getReturnType()))
      return true;
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
    for (const CXXMethodDecl *O : MD->overridden_methods())
      if (returnsDeclaredNonnull(O, Depth + 1))
        return true;
  return false;
}

// The value type of an iterator or range type: a pointer's pointee, or the
// class's value_type member.
static QualType valueTypeOf(QualType T) {
  T = T.getNonReferenceType();
  if (const auto *PT = T->getAs<PointerType>())
    return PT->getPointeeType();
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !RD->hasDefinition())
    return QualType();
  for (const NamedDecl *ND :
       RD->lookup(&RD->getASTContext().Idents.get("value_type")))
    if (const auto *TD = dyn_cast<TypedefNameDecl>(ND))
      return TD->getUnderlyingType();
  return QualType();
}

static const Expr *stripSmartValue(const Expr *E) {
  while (true) {
    E = E->IgnoreParenImpCasts();
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(E))
      E = M->getSubExpr();
    else if (const auto *B = dyn_cast<CXXBindTemporaryExpr>(E))
      E = B->getSubExpr();
    else if (const auto *W = dyn_cast<ExprWithCleanups>(E))
      E = W->getSubExpr();
    else if (const auto *D = dyn_cast<CXXDefaultArgExpr>(E))
      E = D->getExpr();
    else if (const auto *D = dyn_cast<CXXDefaultInitExpr>(E))
      E = D->getExpr();
    else if (const auto *F = dyn_cast<CXXFunctionalCastExpr>(E))
      E = F->getSubExpr();
    else
      return E;
  }
}

// The field E names (a.f, p->f, f, or a structured binding of one).
static const FieldDecl *namedField(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  if (const auto *DRE = dyn_cast<DeclRefExpr>(E)) {
    if (const auto *BD = dyn_cast<BindingDecl>(DRE->getDecl()))
      if (const Expr *B = BD->getBinding())
        return namedField(B);
    return dyn_cast<FieldDecl>(DRE->getDecl());
  }
  if (const auto *ME = dyn_cast<MemberExpr>(E))
    return dyn_cast<FieldDecl>(ME->getMemberDecl());
  return nullptr;
}

// "declare it 'std::unique_ptr<node> _Nullable next'": the keyword goes after
// the type, which is easy to get wrong, so the fix shows the whole spelling.
static std::string declareNullable(const ValueDecl *F) {
  if (!F)
    return "declare it _Nullable";
  return "declare it '" +
         F->getType().getAsString(F->getASTContext().getPrintingPolicy()) +
         " _Nullable " + F->getName().str() + "'";
}

// The non-null member or non-null reference parameter E names, if any: the
// places nothing may empty.
static const ValueDecl *nonnullPlace(const Expr *E) {
  if (const FieldDecl *F = namedField(E))
    return isNonnullField(F) ? F : nullptr;
  if (const auto *DRE = dyn_cast<DeclRefExpr>(E->IgnoreParenImpCasts()))
    if (isNonnullRefParam(DRE->getDecl()))
      return DRE->getDecl();
  return nullptr;
}

// Whether the smart pointer value E is known to be non-null. Place answers
// for a variable or member the caller tracks, or for a std::move whose source
// it saw (std::nullopt: not one it knows).
static bool isNonnullSmartValue(
    const Expr *E,
    llvm::function_ref<std::optional<bool>(const Expr *)> Place) {
  E = stripSmartValue(E);
  if (std::optional<bool> V = Place(E))
    return *V;
  if (const auto *CO = dyn_cast<ConditionalOperator>(E))
    return isNonnullSmartValue(CO->getTrueExpr(), Place) &&
           isNonnullSmartValue(CO->getFalseExpr(), Place);
  if (const auto *CE = dyn_cast<CXXConstructExpr>(E)) {
    if (CE->getNumArgs() == 0)
      return false;
    const Expr *A = CE->getArg(0);
    // shared_ptr(r, p) shares r's ownership but holds p.
    if (CE->getNumArgs() > 1 && isSmartPtrValueType(A->getType()))
      return false;
    return isNonnullSmartValue(A, Place);
  }
  if (const auto *NE = dyn_cast<CXXNewExpr>(E))
    return !NE->shouldNullCheckAllocation();
  if (const auto *CE = dyn_cast<CallExpr>(E)) {
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD)
      return false;
    if (isInStd(FD) && FD->getIdentifier()) {
      StringRef N = FD->getName();
      if (N == "make_unique" || N == "make_shared" ||
          N == "make_unique_for_overwrite" ||
          N == "make_shared_for_overwrite" || N == "allocate_shared" ||
          N == "shared_from_this")
        return true;
      if ((N == "static_pointer_cast" || N == "const_pointer_cast") &&
          CE->getNumArgs() == 1)
        return isNonnullSmartValue(CE->getArg(0), Place);
    }
    return isSmartPtrValueType(FD->getReturnType()) &&
           returnsDeclaredNonnull(FD);
  }
  // A non-null member of any object: the object is live (use after move
  // stops reads of a moved-from local, and nothing else can be moved from).
  // A non-null reference parameter holds an object until the function ends.
  return nonnullPlace(E) != nullptr;
}

// Whether the smart pointer lvalue E lives inside something that still
// reaches it after a move: what a call returns by reference (v[i], v.at(i),
// v.front(), *it, std::get<0>(t), an accessor) or a member of a std class
// (p.first). Moving out would leave an empty owner there for another index or
// accessor to find; use after move only stops the moved expression's own
// variable. std::move, std::forward and std::as_const return their argument.
static bool isElementPlace(const Expr *E) {
  E = E->IgnoreParenImpCasts();
  if (const auto *CE = dyn_cast<CallExpr>(E)) {
    if (!CE->isGLValue())
      return false;
    const FunctionDecl *FD = CE->getDirectCallee();
    if (FD && isInStd(FD) && FD->getIdentifier() && CE->getNumArgs() == 1 &&
        !isa<CXXMethodDecl>(FD) &&
        (FD->getName() == "move" || FD->getName() == "forward" ||
         FD->getName() == "as_const"))
      return isElementPlace(CE->getArg(0));
    // A function that says its result may be empty: callers must check it.
    return !(FD && isDeclaredNullable(FD->getReturnType()));
  }
  if (const auto *ME = dyn_cast<MemberExpr>(E))
    if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl()))
      return !stdRecordName(dyn_cast<CXXRecordDecl>(F->getParent())).empty();
  return false;
}

class SmartMemberChecker {
  Sema &S;
  AnalysisDeclContext &AC;
  const FunctionDecl *Fn;
  ParentMap &PM;
  const CXXRecordDecl *Cls = nullptr;

  // The object this function may move non-null members out of: a move
  // constructor's source parameter, or *this in an &&-qualified method
  // (MoveRootIsThis).
  const VarDecl *MoveRoot = nullptr;
  bool MoveRootIsThis = false;
  // A destructor may run on a moved-from object.
  bool InDtor = false;

  // A place is a variable, or a chain of fields from a variable or from this
  // (nullptr). Each tracked place has one bit: known non-null right now, or
  // for MovedParam, not moved from yet.
  using Key = SmallVector<const Decl *, 3>;
  enum Kind {
    NullableField, // a _Nullable member, reached from a variable or this
    Local,         // a smart pointer local or by-value parameter
    MovedOut,      // a non-null member this function may move out of
    MaybeEmpty,    // a non-null member of *this in its destructor
    MovedParam     // an rvalue reference parameter holding non-null members
  };
  std::map<Key, unsigned> Index;
  SmallVector<Kind, 8> Kinds;
  SmallVector<Key, 8> Keys;
  // Handed out by non-const reference somewhere in the function: a check
  // cannot be trusted.
  llvm::SmallPtrSet<const Decl *, 4> EscapedFields, EscapedVars;
  // Whether the source of each std::move was non-null before it moved.
  llvm::DenseMap<const Expr *, bool> MoveValue;
  llvm::DenseSet<SourceLocation> Reported;
  bool Report = false;

  void error(SourceLocation Loc, const Twine &What, StringRef Fix) {
    if (Report && Loc.isValid() && Reported.insert(Loc).second)
      ban(S, Rule::MayBeNull, Loc, What.str(), Fix);
  }

  static bool isThis(const Expr *E) {
    E = E->IgnoreParenImpCasts();
    if (const auto *U = dyn_cast<UnaryOperator>(E);
        U && U->getOpcode() == UO_Deref)
      E = U->getSubExpr()->IgnoreParenImpCasts();
    return isa<CXXThisExpr>(E);
  }

  std::optional<Key> keyOf(const Expr *E) const {
    E = E->IgnoreParenImpCasts();
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E)) {
      if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl()))
        return Key{VD};
      return std::nullopt;
    }
    const auto *ME = dyn_cast<MemberExpr>(E);
    const auto *F = ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
    if (!F)
      return std::nullopt;
    Key K;
    if (isThis(ME->getBase()))
      K.push_back(nullptr);
    else if (auto BK = keyOf(ME->getBase()))
      K = *BK;
    else
      return std::nullopt;
    K.push_back(F);
    return K;
  }

  std::optional<Kind> kindOf(const Key &K) const {
    if (K.size() == 1) {
      const auto *VD = cast<VarDecl>(K[0]);
      if (VD == MoveRoot && !MoveRootIsThis)
        return MovedParam;
      if (isa<ParmVarDecl>(VD) && VD->getType()->isRValueReferenceType() &&
          holdsNonnullMember(VD->getType()))
        return MovedParam;
      if (VD->hasLocalStorage() && isSmartPtrValueType(VD->getType()))
        return Local;
      // A _Nullable reference parameter is checked like a local: the
      // overlap rule refuses every other path to its referent (another
      // argument, this, a lambda capture), so only uses of it change it.
      if (smartRefParamKind(VD) == SmartField::Nullable)
        return Local;
      return std::nullopt;
    }
    const auto *F = cast<FieldDecl>(K.back());
    SmartField SK = smartFieldKind(F);
    if (SK == SmartField::Nullable)
      return NullableField;
    if (SK != SmartField::Nonnull || K.size() != 2 || F->getParent() != Cls)
      return std::nullopt;
    if ((MoveRootIsThis && K[0] == nullptr) ||
        (MoveRoot && !MoveRootIsThis && K[0] == MoveRoot))
      return MovedOut;
    if (InDtor && K[0] == nullptr)
      return MaybeEmpty;
    return std::nullopt;
  }

  void track(const Key &K, Kind Kd) {
    if (Index.try_emplace(K, Keys.size()).second) {
      Keys.push_back(K);
      Kinds.push_back(Kd);
    }
  }
  std::optional<unsigned> slot(const Key &K) const {
    auto It = Index.find(K);
    if (It == Index.end())
      return std::nullopt;
    return It->second;
  }
  std::optional<unsigned> slot(const Expr *E) const {
    if (auto K = keyOf(E))
      return slot(*K);
    return std::nullopt;
  }
  bool escaped(unsigned I) const {
    if (Kinds[I] == NullableField)
      return EscapedFields.contains(Keys[I].back());
    if (Kinds[I] == Local)
      return EscapedVars.contains(Keys[I][0]);
    return false;
  }
  bool bit(const llvm::BitVector &St, unsigned I) const {
    return St[I] && !escaped(I);
  }

  bool nonnull(const Expr *E, const llvm::BitVector &St) {
    return isNonnullSmartValue(E, [&](const Expr *X) -> std::optional<bool> {
      if (const auto *CE = dyn_cast<CallExpr>(X)) {
        auto It = MoveValue.find(CE);
        if (It != MoveValue.end())
          return It->second;
        return std::nullopt;
      }
      auto K = keyOf(X);
      if (!K)
        return std::nullopt;
      if (auto I = slot(*K))
        return Kinds[*I] != MovedParam && bit(St, *I);
      // Untracked: a non-null member keeps its promise, anything else (a
      // global, a reference, a member we do not follow) may be empty.
      return (K->size() > 1 && isNonnullField(K->back())) ||
             (K->size() == 1 && isNonnullRefParam((*K)[0]));
    });
  }

  void killField(llvm::BitVector &St, const Decl *F) {
    for (unsigned I = 0; I < Keys.size(); ++I)
      if (Kinds[I] == NullableField && Keys[I].back() == F)
        St[I] = false;
  }
  void killNullableFields(llvm::BitVector &St) {
    for (unsigned I = 0; I < Keys.size(); ++I)
      if (Kinds[I] == NullableField)
        St[I] = false;
  }

  std::string memberName(const Expr *E) {
    if (const ValueDecl *P = nonnullPlace(E); P && isa<ParmVarDecl>(P))
      return "non-null reference parameter '" + P->getName().str() + "'";
    if (const FieldDecl *F = namedField(E))
      return "non-null member '" + F->getName().str() + "'";
    return "a non-null member";
  }
  static std::string refillFix(const Expr *E) {
    return "assign a new value with " + smartMaker(E->getType()) + ", or " +
           declareNullable(namedField(E)) + " and check it before use";
  }

  // The place Place takes Value (known non-null or not). A non-null member
  // may only take a non-null value, except where this function may empty it.
  void store(const Expr *Place, bool Value, llvm::BitVector &St,
             SourceLocation Loc, const Twine &What, StringRef Fix) {
    if (std::optional<unsigned> I = slot(Place)) {
      Kind K = Kinds[*I];
      if (K == NullableField)
        killField(St, Keys[*I].back());
      if (K != MovedParam)
        St[*I] = Value;
      return;
    }
    if (nonnullPlace(Place) && !Value)
      error(Loc, What, Fix);
  }

  // The parent of E past parens, implicit casts and temporaries; Child is
  // the last node skipped (the parent's own operand).
  const Stmt *parentOf(const Expr *E, const Expr *&Child) const {
    const Stmt *Cur = E;
    const Stmt *Up = PM.getParent(Cur);
    while (Up && (isa<ParenExpr>(Up) || isa<ImplicitCastExpr>(Up) ||
                  isa<MaterializeTemporaryExpr>(Up))) {
      Cur = Up;
      Up = PM.getParent(Cur);
    }
    Child = cast<Expr>(Cur);
    return Up;
  }

  static bool isMoveCall(const CallExpr *CE) {
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD || !isInStd(FD) || !FD->getIdentifier() || CE->getNumArgs() != 1 ||
        isa<CXXMethodDecl>(FD))
      return false;
    return FD->getName() == "move" ||
           (FD->getName() == "forward" && CE->isXValue());
  }
  static bool isStdCall(const CallExpr *CE, StringRef Name) {
    const FunctionDecl *FD = CE->getDirectCallee();
    return FD && isInStd(FD) && FD->getIdentifier() && FD->getName() == Name &&
           !isa<CXXMethodDecl>(FD);
  }

  // Whether the smart pointer place E is used in a way this checker models
  // (a smart pointer method or operator, std::move, std::swap,
  // std::exchange, a smart pointer reference parameter, see checkSmartRefArgs)
  // or only read. Anything else may change it unseen.
  bool modeledOrRead(const Expr *E) const {
    // Nothing can reset a const smart pointer.
    if (E->getType().isConstQualified())
      return true;
    const Expr *Child;
    const Stmt *Up = parentOf(E, Child);
    if (!Up)
      return false;
    if (smartRefParamKind(paramForArg(Up, Child)) != SmartField::None)
      return true;
    // p.reset(), p.get(): the ParentMap parent of a call's object is the
    // callee MemberExpr. The methods that empty it are modeled in transfer.
    if (const auto *ME = dyn_cast<MemberExpr>(Up);
        ME && isa<CXXMethodDecl>(ME->getMemberDecl()))
      return true;
    if (const auto *OC = dyn_cast<CXXOperatorCallExpr>(Up);
        OC && OC->getNumArgs() > 0 && OC->getArg(0) == Child)
      return true;
    if (const auto *CE = dyn_cast<CallExpr>(Up);
        CE &&
        (isMoveCall(CE) || isStdCall(CE, "swap") || isStdCall(CE, "as_const") ||
         (isStdCall(CE, "exchange") && CE->getArg(0) == Child)))
      return true;
    // q.swap(p): handled like std::swap.
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(Up);
        MC && MC->getNumArgs() == 1 && MC->getArg(0) == Child &&
        isSmartPtrValueType(MC->getImplicitObjectArgument()->getType()) &&
        MC->getMethodDecl() && MC->getMethodDecl()->getIdentifier() &&
        MC->getMethodDecl()->getName() == "swap")
      return true;
    if (const auto *DS = dyn_cast<DeclStmt>(Up)) {
      for (const Decl *D : DS->decls())
        if (const auto *VD = dyn_cast<VarDecl>(D);
            VD && VD->getType()->isReferenceType() &&
            !VD->getType().getNonReferenceType().isConstQualified())
          return false;
      return true;
    }
    // A copy reads the source; return p; moves out of a local implicitly,
    // and nothing runs after it.
    if (const auto *CCE = dyn_cast<CXXConstructExpr>(Up);
        CCE && CCE->getNumArgs() == 1 && CCE->getArg(0) == Child &&
        isSmartPtrValueType(CCE->getType())) {
      if (CCE->getConstructor()->isCopyConstructor())
        return true;
      const Expr *Ignored;
      if (CCE->getConstructor()->isMoveConstructor() &&
          isa_and_nonnull<ReturnStmt>(parentOf(CCE, Ignored)) &&
          isa<DeclRefExpr>(E))
        return true;
    }
    if (isa<ReturnStmt>(Up)) {
      QualType R = Fn->getReturnType();
      return !R->isReferenceType() ||
             R.getNonReferenceType().isConstQualified();
    }
    return onlyReads(S, PM, E);
  }

  // Whether running St may change a _Nullable member checked earlier.
  bool mayChangeMembers(const Stmt *St) const {
    auto TakesCallback = [](ArrayRef<const Expr *> Args) {
      for (const Expr *A : Args) {
        QualType T = A->getType().getNonReferenceType();
        if (T->isFunctionPointerType() || T->isFunctionType() ||
            T->isMemberFunctionPointerType())
          return true;
        if (const auto *RD = T->getAsCXXRecordDecl();
            RD && RD->hasDefinition() &&
            (RD->isLambda() ||
             !RD->lookup(RD->getASTContext()
                             .DeclarationNames.getCXXOperatorName(OO_Call))
                  .empty()))
          return true;
      }
      return false;
    };
    auto LibraryOnly = [&](const FunctionDecl *FD,
                           ArrayRef<const Expr *> Args) {
      return FD && (FD->getBuiltinID() || isTrusted(S, FD->getLocation())) &&
             !callsArgumentSynchronously(FD) && !TakesCallback(Args);
    };
    if (const auto *CE = dyn_cast<CallExpr>(St)) {
      const FunctionDecl *FD = CE->getDirectCallee();
      if (const auto *MD = dyn_cast_or_null<CXXMethodDecl>(FD);
          MD && MD->isInstance() && MD->isConst())
        return false;
      SmallVector<const Expr *, 4> Args(CE->arguments());
      return !LibraryOnly(FD, Args);
    }
    if (const auto *CE = dyn_cast<CXXConstructExpr>(St)) {
      const CXXConstructorDecl *C = CE->getConstructor();
      if (!C || C->isTrivial())
        return false;
      SmallVector<const Expr *, 4> Args(CE->arguments());
      return !LibraryOnly(C, Args);
    }
    if (const auto *DE = dyn_cast<CXXDeleteExpr>(St))
      return runsUserDestructor(DE->getDestroyedType());
    return isa<CoroutineSuspendExpr>(St);
  }

  // The slot whose non-nullness E tests when converted to bool: p, p.get().
  std::optional<unsigned> tested(const Expr *E) const {
    E = E->IgnoreParenImpCasts();
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E)) {
      const CXXMethodDecl *MD = MC->getMethodDecl();
      if (MD &&
          (isa<CXXConversionDecl>(MD) ||
           (MD->getIdentifier() && MD->getName() == "get")) &&
          isSmartPtrValueType(MC->getImplicitObjectArgument()->getType()))
        return slot(MC->getImplicitObjectArgument());
      return std::nullopt;
    }
    if (isSmartPtrValueType(E->getType()))
      return slot(E);
    return std::nullopt;
  }
  static bool evaluatesLast(const CFGBlock &B, const Expr *E) {
    for (auto It = B.rbegin(); It != B.rend(); ++It)
      if (auto CS = It->getAs<CFGStmt>()) {
        const auto *Last = dyn_cast<Expr>(CS->getStmt());
        return Last && Last->IgnoreParenImpCasts() == E->IgnoreParenImpCasts();
      }
    return false;
  }
  // What the Value edge of block B, which branches on C, says: (slot,
  // non-null) facts.
  void edgeFacts(const Expr *C, bool Value, const CFGBlock &B,
                 SmallVectorImpl<std::pair<unsigned, bool>> &Facts) {
    if (!C)
      return;
    C = C->IgnoreParenImpCasts();
    if (const auto *U = dyn_cast<UnaryOperator>(C);
        U && U->getOpcode() == UO_LNot)
      return edgeFacts(U->getSubExpr(), !Value, B, Facts);
    if (const auto *BO = dyn_cast<BinaryOperator>(C); BO && BO->isLogicalOp()) {
      if (Value == (BO->getOpcode() == BO_LAnd)) {
        edgeFacts(BO->getLHS(), Value, B, Facts);
        edgeFacts(BO->getRHS(), Value, B, Facts);
      } else if (evaluatesLast(B, BO->getRHS())) {
        edgeFacts(BO->getRHS(), Value, B, Facts);
      }
      return;
    }
    // p == nullptr, p.get() != nullptr: either order, and through a
    // rewritten C++20 operator.
    BinaryOperatorKind Op = BO_Comma;
    const Expr *L = nullptr, *R = nullptr;
    if (const auto *RW = dyn_cast<CXXRewrittenBinaryOperator>(C)) {
      auto D = RW->getDecomposedForm();
      Op = D.Opcode;
      L = D.LHS;
      R = D.RHS;
    } else if (auto OC = lifetimes::getSafeCXXCall(C);
               OC && OC->getNumArgs() == 2 &&
               (OC->getOperator() == OO_EqualEqual ||
                OC->getOperator() == OO_ExclaimEqual)) {
      Op = OC->getOperator() == OO_EqualEqual ? BO_EQ : BO_NE;
      L = OC->getArg(0);
      R = OC->getArg(1);
    } else if (const auto *BO = dyn_cast<BinaryOperator>(C);
               BO && BO->isEqualityOp()) {
      Op = BO->getOpcode();
      L = BO->getLHS();
      R = BO->getRHS();
    }
    if (L && R && (Op == BO_EQ || Op == BO_NE)) {
      auto IsNull = [](const Expr *E) {
        return isa<CXXNullPtrLiteralExpr, GNUNullExpr>(
            E->IgnoreParenImpCasts());
      };
      if (IsNull(L))
        std::swap(L, R);
      if (IsNull(R))
        if (auto I = tested(L))
          Facts.push_back({*I, Value != (Op == BO_EQ)});
      return;
    }
    if (auto I = tested(C))
      Facts.push_back({*I, Value});
  }

  // Obj, the smart pointer of a * or ->, may be empty?
  void checkDeref(const Expr *Obj, SourceLocation Loc,
                  const llvm::BitVector &St) {
    const Expr *O = stripSmartValue(Obj);
    if (const auto *MC = dyn_cast<CXXMemberCallExpr>(O)) {
      const CXXMethodDecl *MD = MC->getMethodDecl();
      if (isStdMethod(MD, "lock") &&
          stdRecordName(MD->getParent()) == "weak_ptr")
        error(Loc, "dereferencing the result of weak_ptr::lock() unchecked",
              "it is empty once the object is gone; store it (auto sp = "
              "w.lock();) and check it (if (sp))");
      return;
    }
    if (const auto *CE = dyn_cast<CallExpr>(O)) {
      const FunctionDecl *FD = CE->getDirectCallee();
      if (FD && (isDeclaredNullable(FD->getReturnType()) ||
                 (isInStd(FD) && FD->getIdentifier() &&
                  FD->getName() == "dynamic_pointer_cast")))
        error(Loc, "dereferencing a smart pointer that may be empty",
              "store it in a local and check it first (if (p))");
      return;
    }
    const FieldDecl *F = namedField(O);
    std::optional<unsigned> I = slot(O);
    if (!I) {
      // A _Nullable member reached through something no check can cover.
      if (smartFieldKind(F) == SmartField::Nullable)
        error(Loc,
              "dereferencing _Nullable member '" + F->getName() +
                  "' without checking it",
              "check it through a variable or this (if (x.p)) right before "
              "the use");
      return;
    }
    if (bit(St, *I))
      return;
    switch (Kinds[*I]) {
    case Local:
      // Locals are NullChecker's; only a _Nullable parameter is checked here.
      if (const auto *P = dyn_cast<ParmVarDecl>(Keys[*I][0]);
          P && isDeclaredNullable(P->getType().getNonReferenceType()))
        error(Loc,
              "dereferencing _Nullable parameter '" + P->getName() +
                  "' without checking it",
              ("check it first (if (" + P->getName() + "))").str());
      return;
    case NullableField:
      error(Loc,
            "dereferencing _Nullable member '" + F->getName() +
                "' without checking it",
            escaped(*I)
                ? "this function also hands it out by non-const reference, "
                  "so a check cannot be trusted; do not hand it out"
                : "check it first in this function (if (p)), with no call to "
                  "a non-const method or user function in between (bind "
                  "auto &x = *p; once it is checked)");
      return;
    case MovedOut:
      error(Loc, "reading '" + F->getName() + "' after moving out of it",
            "read it before the move");
      return;
    case MaybeEmpty:
      error(Loc,
            "dereferencing member '" + F->getName() +
                "' in a destructor, where a move may have left it empty",
            ("check it first (if (" + F->getName() + "))").str());
      return;
    case MovedParam:
      return;
    }
  }

  // Whether E is the base of a field access (E.f, E->f, (*E).f).
  bool isFieldBase(const Expr *E) const {
    const Expr *Child;
    const Stmt *Up = parentOf(E, Child);
    if (const auto *U = dyn_cast_or_null<UnaryOperator>(Up);
        U && U->getOpcode() == UO_Deref)
      Up = parentOf(U, Child);
    const auto *ME = dyn_cast_or_null<MemberExpr>(Up);
    return ME && isa<FieldDecl>(ME->getMemberDecl());
  }
  const FieldDecl *accessedField(const Expr *E) const {
    const Expr *Child;
    const Stmt *Up = parentOf(E, Child);
    if (const auto *U = dyn_cast_or_null<UnaryOperator>(Up);
        U && U->getOpcode() == UO_Deref)
      Up = parentOf(U, Child);
    const auto *ME = dyn_cast_or_null<MemberExpr>(Up);
    return ME ? dyn_cast<FieldDecl>(ME->getMemberDecl()) : nullptr;
  }
  bool isAssignedTo(const Expr *E) const {
    const Expr *Child;
    const auto *OC = dyn_cast_or_null<CXXOperatorCallExpr>(parentOf(E, Child));
    return OC && OC->getOperator() == OO_Equal && OC->getArg(0) == Child;
  }

  // A use of an object some of whose non-null members may be empty here:
  // a moved rvalue reference parameter, the source of a move after a member
  // moved out, *this in an &&-method after a member moved out, or *this or
  // one of its subobjects in a destructor.
  void checkObjectUse(const Expr *E, const llvm::BitVector &St) {
    const Decl *Root;
    if (const auto *DRE = dyn_cast<DeclRefExpr>(E)) {
      Root = dyn_cast<VarDecl>(DRE->getDecl());
      if (!Root)
        return;
    } else if (isa<CXXThisExpr>(E)) {
      Root = nullptr;
    } else {
      checkSubobjectUse(E);
      return;
    }
    if (!isFieldBase(E)) {
      for (unsigned I = 0; I < Keys.size(); ++I)
        if (Kinds[I] == MovedOut && Keys[I][0] == Root && !St[I]) {
          error(E->getExprLoc(),
                "using the object after moving out of its non-null member '" +
                    cast<FieldDecl>(Keys[I].back())->getName() + "'",
                "move members out last, after the last use of the object");
          return;
        }
    }
    if (Root) {
      auto I = slot(Key{Root});
      if (!I || Kinds[*I] != MovedParam || St[*I] || isAssignedTo(E))
        return;
      // Derived(Derived &&o) : Base(std::move(o)), m(std::move(o.m)).
      if (const FieldDecl *F = accessedField(E);
          Root == MoveRoot && F && F->getParent() == Cls)
        return;
      error(E->getExprLoc(),
            "'" + cast<VarDecl>(Root)->getName() +
                "' is used after it was moved from",
            "assign it a new value first");
      return;
    }
    if (!InDtor || isFieldBase(E) ||
        !holdsNonnullMember(S.Context.getCanonicalTagType(Cls)))
      return;
    error(E->getExprLoc(),
          "using the object in a destructor of a class with non-null smart "
          "pointer members",
          "a move may have left them empty, and what this calls expects "
          "them set; work on the members directly here");
  }
  // this->s in a destructor, where s holds non-null members a move may have
  // emptied: only its fields and its assignment.
  void checkSubobjectUse(const Expr *E) {
    if (!InDtor || isSmartPtrValueType(E->getType()) ||
        !holdsNonnullMember(E->getType()))
      return;
    auto K = keyOf(E);
    if (!K || (*K)[0] != nullptr || isFieldBase(E) || isAssignedTo(E))
      return;
    error(E->getExprLoc(),
          "using member '" + cast<FieldDecl>(K->back())->getName() +
              "' in a destructor, where a move may have left its non-null "
              "members empty",
          "work on its members directly here");
  }

  void transferStmt(const Stmt *St0, llvm::BitVector &St) {
    if (const auto *DS = dyn_cast<DeclStmt>(St0)) {
      for (const Decl *D : DS->decls())
        if (const auto *VD = dyn_cast<VarDecl>(D)) {
          // A declaration in a loop is a new object each time.
          for (unsigned I = 0; I < Keys.size(); ++I)
            if (Keys[I][0] == VD && Kinds[I] != MovedParam)
              St[I] = false;
          if (auto I = slot(Key{VD}))
            St[*I] = VD->getInit() && nonnull(VD->getInit(), St);
        }
      return;
    }
    if (const auto *RS = dyn_cast<ReturnStmt>(St0)) {
      if (RS->getRetValue() && isSmartPtrValueType(Fn->getReturnType()) &&
          returnsDeclaredNonnull(Fn) && !nonnull(RS->getRetValue(), St))
        error(RS->getBeginLoc(),
              "returning a value that may be null from a function declared "
              "to return _Nonnull",
              "return " + smartMaker(Fn->getReturnType()) +
                  "(...) or a pointer checked non-null first");
      return;
    }
    const auto *E = dyn_cast<Expr>(St0);
    if (!E)
      return;

    if (const auto *CE = dyn_cast<CallExpr>(E)) {
      if (isMoveCall(CE)) {
        handleMove(CE, St);
      } else if (isStdCall(CE, "swap") && CE->getNumArgs() == 2) {
        handleSwap(CE->getArg(0), CE->getArg(1), CE->getExprLoc(), St);
      } else if (isStdCall(CE, "exchange") && CE->getNumArgs() == 2 &&
                 isSmartPtrValueType(CE->getArg(0)->getType())) {
        const Expr *Obj = CE->getArg(0);
        bool V = nonnull(CE->getArg(1), St);
        MoveValue[CE] = nonnull(Obj, St);
        store(Obj, V, St, CE->getExprLoc(),
              "std::exchange of " + memberName(Obj) +
                  " with a value that may be null",
              "exchange it with " + smartMaker(Obj->getType()) +
                  "(...) or a pointer checked non-null, or " +
                  declareNullable(namedField(Obj)));
      } else {
        checkAlgorithm(CE);
      }
    }
    if (isa<CallExpr>(E) || isa<CXXConstructExpr>(E))
      checkSmartRefArgs(E, St);

    if (auto OC = lifetimes::getSafeCXXCall(E);
        OC && OC->getNumArgs() >= 1 &&
        isSmartPtrValueType(OC->getArg(0)->getType())) {
      const Expr *Obj = OC->getArg(0);
      if (OC->getOperator() == OO_Equal && OC->getNumArgs() == 2) {
        bool V = nonnull(OC->getArg(1), St);
        store(Obj, V, St, OC->getExprLoc(),
              "assigning a value that may be null to " + memberName(Obj),
              "assign " + smartMaker(Obj->getType()) +
                  "(...) or a pointer checked non-null first, or " +
                  declareNullable(namedField(Obj)));
      } else if (OC->getOperator() == OO_Star ||
                 OC->getOperator() == OO_Arrow) {
        checkDeref(Obj, OC->getExprLoc(), St);
        // Past a dereference the program stopped or the pointer was set.
        if (auto I = slot(Obj); I && Kinds[*I] != MovedParam)
          St[*I] = true;
      }
    } else if (const auto *MC = dyn_cast<CXXMemberCallExpr>(E)) {
      const Expr *Obj = MC->getImplicitObjectArgument();
      const CXXMethodDecl *MD = MC->getMethodDecl();
      if (MD && MD->getIdentifier() && isSmartPtrValueType(Obj->getType())) {
        StringRef N = MD->getName();
        if (N == "reset") {
          bool V = MC->getNumArgs() > 0 && nonnull(MC->getArg(0), St);
          store(Obj, V, St, MC->getExprLoc(), "resetting " + memberName(Obj),
                refillFix(Obj));
        } else if (N == "release") {
          store(Obj, false, St, MC->getExprLoc(),
                "releasing " + memberName(Obj), refillFix(Obj));
        } else if (N == "swap" && MC->getNumArgs() == 1) {
          handleSwap(Obj, MC->getArg(0), MC->getExprLoc(), St);
        } else if (N == "get") {
          // *p.get() and p.get()->m dereference p.
          const Expr *Child;
          const Stmt *Up = parentOf(MC, Child);
          if ((isa_and_nonnull<UnaryOperator>(Up) &&
               cast<UnaryOperator>(Up)->getOpcode() == UO_Deref) ||
              (isa_and_nonnull<MemberExpr>(Up) &&
               cast<MemberExpr>(Up)->isArrow()))
            checkDeref(Obj, MC->getExprLoc(), St);
        } else if (!MD->isConst() && N != "get_deleter" && nonnullPlace(Obj) &&
                   !slot(Obj)) {
          error(MC->getExprLoc(), "calling '" + N + "' on " + memberName(Obj),
                refillFix(Obj));
        }
      }
    }

    if (isa<MemberExpr>(E) || isa<DeclRefExpr>(E)) {
      // A non-null member bound to a non-const reference, or its address
      // taken: whoever holds it could empty it.
      const ValueDecl *F = nonnullPlace(E);
      if (F && isSmartPtrValueType(E->getType().getNonReferenceType()) &&
          !modeledOrRead(E) && !(InDtor && slot(E)))
        error(E->getExprLoc(), "a non-const reference to " + memberName(E),
              "the code holding it could reset it; pass it as a const "
              "reference, or pass *" +
                  F->getName().str());
    }
    if (isa<MemberExpr>(E) || isa<DeclRefExpr>(E) || isa<CXXThisExpr>(E))
      checkObjectUse(E, St);

    if (const auto *IL = dyn_cast<InitListExpr>(E)) {
      if (const InitListExpr *Sem =
              IL->isSemanticForm() ? IL : IL->getSemanticForm())
        checkAggregate(Sem->getType(), Sem->inits(), Sem->getBeginLoc(), St);
    } else if (const auto *PL = dyn_cast<CXXParenListInitExpr>(E)) {
      checkAggregate(PL->getType(), PL->getInitExprs(), PL->getBeginLoc(), St);
    }

    // Storing a pointer or a whole object may change what a _Nullable member
    // chain reaches; so may a call. A number cannot.
    if (const auto *BO = dyn_cast<BinaryOperator>(E);
        BO && BO->isAssignmentOp() &&
        (BO->getType()->isPointerType() || BO->getType()->isRecordType()))
      killNullableFields(St);
    if (const auto *UO = dyn_cast<UnaryOperator>(E);
        UO && UO->isIncrementDecrementOp() && UO->getType()->isPointerType())
      killNullableFields(St);
    if (mayChangeMembers(E))
      killNullableFields(St);
  }

  // A smart pointer passed by non-const reference: a non-null parameter
  // needs a value known to be non-null (the callee trusts it and keeps it
  // so); a _Nullable one may come back empty.
  void checkSmartRefArgs(const Expr *Call, llvm::BitVector &St) {
    ArrayRef<const Expr *> Args;
    if (const auto *CE = dyn_cast<CallExpr>(Call))
      Args = ArrayRef(CE->getArgs(), CE->getNumArgs());
    else
      Args = ArrayRef(cast<CXXConstructExpr>(Call)->getArgs(),
                      cast<CXXConstructExpr>(Call)->getNumArgs());
    for (const Expr *A : Args) {
      const ParmVarDecl *P = paramForArg(Call, A);
      SmartField K = smartRefParamKind(P);
      if (K == SmartField::Nonnull && !nonnull(A, St))
        error(A->getExprLoc(),
              "passing a smart pointer that may be null to non-null reference "
              "parameter '" +
                  P->getName() + "'",
              "check it first or assign " + smartMaker(A->getType()) +
                  "(...); a parameter that may be empty is declared " +
                  "std::" + stdRecordName(A->getType()).str() +
                  "<T> _Nullable &");
      else if (K == SmartField::Nullable)
        store(A, false, St, A->getExprLoc(),
              "passing " + memberName(A) +
                  " to _Nullable reference parameter '" + P->getName() +
                  "', which may empty it",
              "pass it to a parameter that is not _Nullable, or declare it "
              "_Nullable too");
    }
  }

  void handleSwap(const Expr *A, const Expr *B, SourceLocation Loc,
                  llvm::BitVector &St) {
    if (!isSmartPtrValueType(A->getType()) ||
        !isSmartPtrValueType(B->getType()))
      return;
    bool VA = nonnull(A, St), VB = nonnull(B, St);
    StringRef Fix = "swap it with another non-null member or a pointer "
                    "checked non-null, or declare it _Nullable";
    store(A, VB, St, Loc,
          "swapping " + memberName(A) + " with a value that may be null", Fix);
    store(B, VA, St, Loc,
          "swapping " + memberName(B) + " with a value that may be null", Fix);
  }

  // std::move(X), or std::forward<T>(X) as an rvalue.
  void handleMove(const CallExpr *CE, llvm::BitVector &St) {
    const Expr *X = CE->getArg(0);
    QualType T = X->getType();
    if (isSmartPtrValueType(T)) {
      MoveValue[CE] = nonnull(X, St);
      const ValueDecl *F = nonnullPlace(X);
      std::optional<unsigned> I = slot(X);
      std::string MoveFix =
          F ? "it would be empty afterwards; use std::exchange(" +
                  F->getName().str() + ", " + smartMaker(T) +
                  "(...)) to take it and put a new value in, or declare it "
                  "_Nullable"
            : "";
      if (!I) {
        if (F) {
          error(CE->getExprLoc(), "moving out of " + memberName(X), MoveFix);
          MoveValue[CE] = true;
        } else if (isElementPlace(X)) {
          std::string Text =
              Lexer::getSourceText(
                  CharSourceRange::getTokenRange(X->getSourceRange()),
                  S.getSourceManager(), S.getLangOpts())
                  .str();
          error(CE->getExprLoc(), "moving out of element '" + Text + "'",
                "it would be empty while its container can still reach it; "
                "use std::exchange(" +
                    Text + ", " + smartMaker(T) +
                    "(...)) to take it and put a new value in, or hold "
                    "std::optional elements and check them before use");
        }
        return;
      }
      Kind Kd = Kinds[*I];
      if (Kd == NullableField)
        killField(St, Keys[*I].back());
      if (Kd != MovedParam)
        St[*I] = false;
      return;
    }
    if (!holdsNonnullMember(T))
      return;
    if (const auto *DRE = dyn_cast<DeclRefExpr>(X->IgnoreParenImpCasts()))
      if (const auto *VD = dyn_cast<VarDecl>(DRE->getDecl())) {
        // Use after move on a local stops its later reads.
        if (!VD->getType()->isReferenceType() && VD->isLocalVarDeclOrParm())
          return;
        if (auto I = slot(Key{VD}); I && Kinds[*I] == MovedParam) {
          St[*I] = false;
          return;
        }
      }
    error(CE->getExprLoc(),
          "moving out of an object with a non-null smart pointer member "
          "that is not a local variable",
          "the member would be empty while the object can still be reached; "
          "move only local variables (later uses are then refused), or "
          "std::exchange it with a new value");
  }

  void checkAggregate(QualType T, ArrayRef<Expr *> Inits, SourceLocation Loc,
                      const llvm::BitVector &St) {
    const auto *RD = T->getAsCXXRecordDecl();
    if (!RD || RD->isUnion() || !RD->hasDefinition())
      return;
    unsigned I = RD->getNumBases();
    for (const FieldDecl *F : RD->fields()) {
      if (F->isUnnamedBitField())
        continue;
      const Expr *Init = I < Inits.size() ? Inits[I] : nullptr;
      ++I;
      if (!isNonnullField(F) || (Init && nonnull(Init, St)))
        continue;
      error(Init && Init->getBeginLoc().isValid() ? Init->getBeginLoc() : Loc,
            "initializing non-null member '" + F->getName() +
                "' with a value that may be null",
            "initialize it with " + smartMaker(F->getType()) +
                "(...) or a pointer checked non-null, or " +
                declareNullable(F));
    }
  }

  // std::remove, remove_if, unique and the range forms of std::move leave
  // moved-from elements behind in the range.
  void checkAlgorithm(const CallExpr *CE) {
    const FunctionDecl *FD = CE->getDirectCallee();
    if (!FD || CE->getNumArgs() == 0)
      return;
    const auto *MD = dyn_cast<CXXMethodDecl>(FD);
    if (!isInStd(FD) && !(MD && isInStd(MD->getParent())))
      return;
    StringRef N = calledName(FD);
    if (!(N == "remove" || N == "remove_if" || N == "unique" ||
          ((N == "move" || N == "move_backward") && CE->getNumArgs() >= 2)))
      return;
    // A ranges:: algorithm object passes itself first.
    unsigned First = isa<CXXOperatorCallExpr>(CE) ? 1 : 0;
    if (First >= CE->getNumArgs())
      return;
    QualType V = valueTypeOf(CE->getArg(First)->getType());
    if (!V.isNull() && holdsNonnullMember(V))
      error(CE->getExprLoc(),
            "std::" + N +
                " on elements that hold a non-null smart pointer member",
            "it leaves moved-from elements in the range; use std::erase_if, "
            "or erase the tail in the same statement");
  }

  void transferInit(const CXXCtorInitializer *I, llvm::BitVector &St) {
    const FieldDecl *F = I->getMember();
    if (!F || !I->getInit())
      return;
    const Expr *Init = I->getInit();
    if (auto Sl = slot(Key{nullptr, F})) {
      St[*Sl] = nonnull(Init, St);
      return;
    }
    if (!isNonnullField(F) || nonnull(Init, St))
      return;
    error(I->isWritten() ? I->getSourceLocation() : Fn->getLocation(),
          "a constructor that leaves non-null member '" + F->getName() +
              "' empty or possibly null",
          "initialize it in the member initializer list or with a default "
          "member initializer, from " +
              smartMaker(F->getType()) +
              "(...) or a pointer checked non-null, or " + declareNullable(F));
  }

  void transfer(const CFGBlock &B, llvm::BitVector &St) {
    for (const CFGElement &E : B) {
      if (auto CS = E.getAs<CFGStmt>()) {
        transferStmt(CS->getStmt(), St);
      } else if (auto CI = E.getAs<CFGInitializer>()) {
        transferInit(CI->getInitializer(), St);
      } else if (auto D = E.getAs<CFGImplicitDtor>()) {
        const CXXDestructorDecl *DD = D->getDestructorDecl(S.Context);
        if (DD &&
            runsUserDestructor(S.Context.getCanonicalTagType(DD->getParent())))
          killNullableFields(St);
      }
    }
  }

  // Finds the places the function names, the ones it hands out by non-const
  // reference, and whether it touches anything this checker cares about.
  class Collector : public RecursiveASTVisitor<Collector> {
    SmartMemberChecker &C;

  public:
    bool Relevant = false;
    explicit Collector(SmartMemberChecker &C) : C(C) {}
    bool shouldVisitLambdaBody() const { return false; }

    void see(const Expr *E) {
      auto K = C.keyOf(E);
      if (!K)
        return;
      auto Kd = C.kindOf(*K);
      if (!Kd)
        return;
      if ((*Kd == NullableField || *Kd == Local) &&
          isSmartPtrValueType(E->getType()) && !C.modeledOrRead(E)) {
        if (*Kd == NullableField)
          C.EscapedFields.insert(K->back());
        else
          C.EscapedVars.insert((*K)[0]);
      }
      C.track(*K, *Kd);
      Relevant = true;
    }
    bool VisitMemberExpr(MemberExpr *ME) {
      if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
          F && (smartFieldKind(F) != SmartField::None ||
                holdsNonnullMember(F->getType())))
        Relevant = true;
      see(ME);
      return true;
    }
    bool VisitDeclRefExpr(DeclRefExpr *DRE) {
      if (isa<BindingDecl>(DRE->getDecl()) && namedField(DRE))
        Relevant = true;
      see(DRE);
      return true;
    }
    bool VisitCallExpr(CallExpr *CE) {
      if (isSmartPtrValueType(CE->getType()) ||
          (isMoveCall(CE) && holdsNonnullMember(CE->getArg(0)->getType())))
        Relevant = true;
      for (const Expr *A : CE->arguments())
        if (smartRefParamKind(paramForArg(CE, A)) != SmartField::None)
          Relevant = true;
      if (const FunctionDecl *FD = CE->getDirectCallee()) {
        StringRef N = calledName(FD);
        if (N == "remove" || N == "remove_if" || N == "unique" || N == "move" ||
            N == "move_backward")
          Relevant = true;
      }
      return true;
    }
    bool VisitCXXConstructExpr(CXXConstructExpr *CE) {
      for (const Expr *A : CE->arguments())
        if (smartRefParamKind(paramForArg(CE, A)) != SmartField::None)
          Relevant = true;
      return true;
    }
    bool VisitInitListExpr(InitListExpr *IL) {
      if (holdsNonnullMember(IL->getType()))
        Relevant = true;
      return true;
    }
    bool VisitCXXParenListInitExpr(CXXParenListInitExpr *PL) {
      if (holdsNonnullMember(PL->getType()))
        Relevant = true;
      return true;
    }
  };

public:
  SmartMemberChecker(Sema &S, AnalysisDeclContext &AC)
      : S(S), AC(AC), Fn(dyn_cast_or_null<FunctionDecl>(AC.getDecl())),
        PM(AC.getParentMap()) {}

  void run() {
    if (!Fn || !Fn->hasBody())
      return;
    if (const auto *MD = dyn_cast<CXXMethodDecl>(Fn);
        MD && MD->isInstance() && !MD->getParent()->isLambda()) {
      Cls = MD->getParent();
      const auto *Ctor = dyn_cast<CXXConstructorDecl>(MD);
      bool InMoveCtor = Ctor && Ctor->isMoveConstructor();
      InDtor = isa<CXXDestructorDecl>(MD);
      if (InMoveCtor && MD->getNumParams() >= 1)
        MoveRoot = MD->getParamDecl(0);
      else if (MD->getRefQualifier() == RQ_RValue)
        MoveRootIsThis = true;
    }

    Collector Col(*this);
    Col.TraverseStmt(const_cast<Stmt *>(Fn->getBody()));
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(Fn))
      for (const CXXCtorInitializer *I : Ctor->inits()) {
        if (smartFieldKind(I->getMember()) != SmartField::None)
          Col.Relevant = true;
        if (I->getInit())
          Col.TraverseStmt(I->getInit());
      }
    // The class's own non-null members that start possibly empty, or that
    // this function may move out of.
    if (Cls)
      for (const FieldDecl *F : Cls->fields()) {
        if (!isNonnullField(F))
          continue;
        for (const Decl *Root : {static_cast<const Decl *>(nullptr),
                                 static_cast<const Decl *>(MoveRoot)})
          if (auto Kd = kindOf(Key{Root, F})) {
            track(Key{Root, F}, *Kd);
            Col.Relevant = true;
          }
      }
    if (MoveRoot)
      track(Key{MoveRoot}, MovedParam);
    if (llvm::any_of(Fn->parameters(), isNonnullRefParam))
      Col.Relevant = true;
    if (!Col.Relevant && !returnsDeclaredNonnull(Fn))
      return;

    CFG *Cfg = AC.getCFG();
    if (!Cfg)
      return;
    unsigned N = Keys.size();
    llvm::BitVector Entry(N);
    for (unsigned I = 0; I < N; ++I)
      Entry[I] = Kinds[I] == MovedOut || Kinds[I] == MovedParam;

    std::vector<llvm::BitVector> Out(Cfg->getNumBlockIDs(), llvm::BitVector(N));
    std::vector<bool> Seen(Cfg->getNumBlockIDs(), false);
    // Must facts: a place is non-null at a join only if it is on every
    // incoming edge seen so far.
    auto In = [&](const CFGBlock &B) {
      if (&B == &Cfg->getEntry())
        return Entry;
      llvm::BitVector St(N, true);
      bool Any = false;
      for (CFGBlock::const_pred_iterator P = B.pred_begin(); P != B.pred_end();
           ++P) {
        const CFGBlock *PB = *P;
        if (!PB || !Seen[PB->getBlockID()])
          continue;
        llvm::BitVector From = Out[PB->getBlockID()];
        if (PB->succ_size() == 2 &&
            !PB->getTerminator().isTemporaryDtorsBranch()) {
          bool TrueEdge = *PB->succ_begin() == &B;
          bool FalseEdge = *(PB->succ_begin() + 1) == &B;
          SmallVector<std::pair<unsigned, bool>, 2> Facts;
          if (TrueEdge != FalseEdge)
            edgeFacts(dyn_cast_or_null<Expr>(PB->getTerminatorCondition()),
                      TrueEdge, *PB, Facts);
          for (auto [I, NonNull] : Facts)
            if (Kinds[I] != MovedParam)
              From[I] = NonNull;
        }
        St &= From;
        Any = true;
      }
      if (!Any)
        St.reset();
      return St;
    };
    ForwardDataflowWorklist WL(*Cfg, AC);
    WL.enqueueBlock(&Cfg->getEntry());
    while (const CFGBlock *B = WL.dequeue()) {
      llvm::BitVector St = In(*B);
      transfer(*B, St);
      if (!Seen[B->getBlockID()] || St != Out[B->getBlockID()]) {
        Seen[B->getBlockID()] = true;
        Out[B->getBlockID()] = St;
        WL.enqueueSuccessors(B);
      }
    }
    Report = true;
    for (const CFGBlock *B : *Cfg) {
      if (!Seen[B->getBlockID()])
        continue;
      llvm::BitVector St = In(*B);
      transfer(*B, St);
    }
  }
};
} // namespace

static bool makesTemporary(const Stmt *St) {
  if (!St)
    return false;
  if (isa<MaterializeTemporaryExpr, CXXBindTemporaryExpr>(St))
    return true;
  if (const auto *CE = dyn_cast<CXXConstructExpr>(St);
      CE && CE->getConstructor()->getParent()->isInStdNamespace() &&
      stdRecordName(CE->getType()) == "basic_string")
    return true;
  for (const Stmt *C : St->children())
    if (makesTemporary(C))
      return true;
  return false;
}

// A member initializer runs before the members after it (and the body) are
// built: it may read only members declared before Field, and may not call
// methods or hand out this.
static void checkInitUsesOnlyBuiltMembers(Sema &S, const FieldDecl *Field,
                                          const Expr *Init) {
  struct Finder : RecursiveASTVisitor<Finder> {
    Sema &S;
    const FieldDecl *Field;
    Finder(Sema &S, const FieldDecl *F) : S(S), Field(F) {}
    // A lambda's body runs later, but its init-captures run here.
    bool TraverseLambdaExpr(LambdaExpr *LE) {
      for (Expr *Init : LE->capture_inits())
        if (Init)
          TraverseStmt(Init);
      return true;
    }
    bool VisitMemberExpr(MemberExpr *ME) {
      if (!isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()))
        return true;
      if (isa<CXXMethodDecl>(ME->getMemberDecl()))
        refuse(S, ME->getMemberLoc(), Rule::CallingMethodMemberInitializer);
      else if (const auto *F = dyn_cast<FieldDecl>(ME->getMemberDecl());
               F &&
               (!Field ||
                (!(F->getParent() != Field->getParent() &&
                   cast<CXXRecordDecl>(Field->getParent())
                       ->isDerivedFrom(cast<CXXRecordDecl>(F->getParent()))) &&
                 (F->getParent() != Field->getParent() ||
                  F->getFieldIndex() >= Field->getFieldIndex()))))
        refuse(S, ME->getMemberLoc(), Rule::ReadingMemberBeforeBuilt);
      return true;
    }
    bool VisitCXXThisExpr(CXXThisExpr *TE) {
      if (TE->isImplicit())
        return true;
      ban(S, Rule::ReadingMemberBeforeBuilt, TE->getBeginLoc(), "using 'this' in a member initializer",
          "the object is not built yet");
      return true;
    }
  } F(S, Field);
  F.TraverseStmt(const_cast<Expr *>(Init));
}

static bool getImplicitObjectLifetimeBound(const FunctionDecl *FD) {
  return lifetimes::implicitObjectParamIsLifetimeBound(FD) &&
         !lifetimes::safeCXXElidedLifetimeBound(FD);
}

// Each borrow field of a view class comes from its own constructor
// parameter. The call-site overlap check keeps the parameters apart, so no
// two fields of one view alias (a vector& and a span of the same vector).
static void checkViewFieldsDistinct(Sema &S, const CXXConstructorDecl *Ctor) {
  llvm::DenseMap<const ParmVarDecl *, const CXXCtorInitializer *> Used;
  for (const CXXCtorInitializer *I : Ctor->inits()) {
    // A view-class base borrows like a field does.
    const FieldDecl *F = I->getMember();
    if (!I->isBaseInitializer() && (!F || !containsBorrow(F->getType())))
      continue;
    struct Params : RecursiveASTVisitor<Params> {
      llvm::SmallPtrSet<const ParmVarDecl *, 2> Set;
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        if (const auto *P = dyn_cast<ParmVarDecl>(E->getDecl()))
          Set.insert(P);
        return true;
      }
    } P;
    struct Names : RecursiveASTVisitor<Names> {
      bool Found = false;
      bool VisitMemberExpr(MemberExpr *E) {
        Found |= isa<FieldDecl>(E->getMemberDecl());
        return true;
      }
      bool VisitCXXThisExpr(CXXThisExpr *) {
        Found = true;
        return true;
      }
      bool VisitDeclRefExpr(DeclRefExpr *E) {
        Found |= isa<VarDecl>(E->getDecl());
        return true;
      }
    };
    if (const auto *DI =
            dyn_cast<CXXDefaultInitExpr>(I->getInit()->IgnoreImplicit());
        DI && [&] {
          Names N;
          N.TraverseStmt(const_cast<Expr *>(DI->getExpr()));
          return N.Found;
        }()) {
      refuse(S, I->getSourceLocation().isValid() ? I->getSourceLocation()
                                           : Ctor->getLocation(), Rule::DefaultMemberInitializerBorrowFieldView);
      return;
    }
    struct Fields : RecursiveASTVisitor<Fields> {
      bool Found = false;
      bool VisitMemberExpr(MemberExpr *E) {
        if (isa<FieldDecl>(E->getMemberDecl()) &&
            isa<CXXThisExpr>(E->getBase()->IgnoreParenImpCasts()))
          Found = true;
        return true;
      }
    } Fs;
    Fs.TraverseStmt(I->getInit());
    if (Fs.Found) {
      refuse(S, I->getSourceLocation(), Rule::BorrowFieldViewClassSetAnother);
      return;
    }
    P.TraverseStmt(I->getInit());
    for (const ParmVarDecl *PVD : P.Set)
      if (auto [It, New] = Used.try_emplace(PVD, I); !New) {
        refuse(S, I->getSourceLocation(), Rule::TwoFieldsViewClassBorrowingOne);
        return;
      }
  }
}

// The lifetimebound rules a caller relies on: on references, pointers and
// views only, and the same on every declaration and every override.
static void checkLifetimeBoundSignature(Sema &S, const FunctionDecl *FD) {
  // Callers are checked against the first declaration (what a member call
  // into an __unsafe body may do, a view method's contract), so a body that
  // is __unsafe only from a later declaration would be trusted unchecked.
  // A template reaches here only as an instantiation: judge the declarations
  // written in the source, from the definition the instantiation came from
  // (a member's pattern is its declaration in the class).
  const FunctionDecl *Written = FD;
  if (const FunctionDecl *P = FD->getTemplateInstantiationPattern()) {
    const FunctionDecl *Def = nullptr;
    Written = P->isDefined(Def) ? Def : P;
  }
  if (const FunctionDecl *First =
          lifetimes::getSafeCXXFirstWrittenDecl(Written);
      First && First != Written &&
      llvm::any_of(Written->attrs(),
                   [](const Attr *A) { return isSuppressed(A); }) &&
      !llvm::any_of(First->attrs(),
                    [](const Attr *A) { return isSuppressed(A); }))
    refuse(S, Written->getLocation(), Rule::_UnsafeLaterDeclarationOnly);
  for (const ParmVarDecl *P : FD->parameters())
    if (P->hasAttr<LifetimeBoundAttr>()) {
      QualType T = P->getType();
      // A container of views passed by value lends what its elements
      // borrow, as a view passed by value does.
      if (!T->isReferenceType() && !T->isPointerType() &&
          !lifetimes::isPointerLikeType(T) &&
          lifetimes::getSafeCXXContainedView(T).isNull())
        refuse(S, P->getLocation(), Rule::ClangLifetimeboundParameterPassedValue);
    }
  // A contract inferred from the body (an implicit attribute on the last
  // declaration) only narrows what earlier callers assumed, so it is not a
  // disagreement.
  auto hasWrittenLifetimeBound = [](const ParmVarDecl *P) {
    return llvm::any_of(P->specific_attrs<LifetimeBoundAttr>(),
                        [](const LifetimeBoundAttr *A) { return !A->isImplicit(); });
  };
  auto Same = [](const FunctionDecl *A, const FunctionDecl *B) {
    if (A->getNumParams() != B->getNumParams())
      return true;
    for (unsigned I = 0; I < A->getNumParams(); ++I)
      if (lifetimes::paramIsLifetimeBound(*A->getParamDecl(I)) !=
          lifetimes::paramIsLifetimeBound(*B->getParamDecl(I)))
        return false;
    return lifetimes::implicitObjectParamIsLifetimeBound(A) ==
           lifetimes::implicitObjectParamIsLifetimeBound(B);
  };
  for (const FunctionDecl *R : FD->redecls())
    if (R != FD)
      for (unsigned I = 0; I < FD->getNumParams() && I < R->getNumParams(); ++I)
        if (hasWrittenLifetimeBound(FD->getParamDecl(I)) !=
            hasWrittenLifetimeBound(R->getParamDecl(I))) {
          refuse(S, FD->getLocation(), Rule::DeclarationsDisagreeAboutClangLifetimebound);
          return;
        }
  if (const auto *MD = dyn_cast<CXXMethodDecl>(FD))
    for (const CXXMethodDecl *Base : MD->overridden_methods())
      if (!Same(MD, Base))
        refuse(S, FD->getLocation(), Rule::OverrideBorrowsParametersMethodOverrides);
}

static bool isAllocationFunction(const FunctionDecl *FD) {
  switch (FD->getOverloadedOperator()) {
  case OO_New:
  case OO_Delete:
  case OO_Array_New:
  case OO_Array_Delete:
    return true;
  default:
    return false;
  }
}

// The method opens with a one-argument scoped_lock, lock_guard or unique_lock
// on this monitor's mutex. More arguments (defer_lock, try_to_lock,
// adopt_lock) would leave the mutex unlocked.
static bool locksFirst(const CXXMethodDecl *MD) {
  const auto *Body = dyn_cast_or_null<CompoundStmt>(MD->getBody());
  if (!Body || Body->body_empty())
    return false;
  const auto *DS = dyn_cast<DeclStmt>(Body->body_front());
  const auto *VD = DS && DS->isSingleDecl()
                       ? dyn_cast<VarDecl>(DS->getSingleDecl())
                       : nullptr;
  if (!VD || !VD->getInit())
    return false;
  StringRef L = stdRecordName(VD->getType());
  const auto *CE = dyn_cast<CXXConstructExpr>(VD->getInit()->IgnoreImplicit());
  if (!CE || CE->getNumArgs() != 1 ||
      !(L == "scoped_lock" || L == "lock_guard" || L == "unique_lock"))
    return false;
  const auto *ME = dyn_cast<MemberExpr>(CE->getArg(0)->IgnoreParenImpCasts());
  return ME && isa<CXXThisExpr>(ME->getBase()->IgnoreParenImpCasts()) &&
         isa<FieldDecl>(ME->getMemberDecl()) &&
         stdRecordName(ME->getType()) == "mutex";
}

// The body (lambdas included) names a field of the method's own class.
static bool namesOwnField(const CXXMethodDecl *MD) {
  struct V : RecursiveASTVisitor<V> {
    const CXXRecordDecl *RD;
    bool Found = false;
    // this used other than to call a method: *this reaches every field
    // (auto &[m, v] = *this).
    unsigned Thises = 0, MethodCalls = 0;
    bool VisitCXXThisExpr(CXXThisExpr *) {
      ++Thises;
      return true;
    }
    bool VisitMemberExpr(MemberExpr *E) {
      if (const auto *F = dyn_cast<FieldDecl>(E->getMemberDecl()))
        Found |= F->getParent()->getCanonicalDecl() == RD->getCanonicalDecl();
      else if (isa<CXXMethodDecl>(E->getMemberDecl()) &&
               isa<CXXThisExpr>(E->getBase()->IgnoreParenImpCasts()))
        ++MethodCalls;
      return !Found;
    }
  } Vis;
  Vis.RD = MD->getParent();
  if (const Stmt *Body = MD->getBody())
    Vis.TraverseStmt(const_cast<Stmt *>(Body));
  return Vis.Found || Vis.Thises > Vis.MethodCalls;
}

// A monitor's fields are reached only through this, under its own lock: o->x_
// on another instance would skip o's mutex. A locked method calling another
// method on this would lock the std::mutex twice.
namespace {
class MonitorAccessVisitor : public RecursiveASTVisitor<MonitorAccessVisitor> {
  Sema &S;
  bool Locked;
  // Waits at the start of a locked method, before any borrow exists.
  llvm::SmallPtrSet<const Expr *, 4> PrologueWaits;
  llvm::SmallPtrSet<const Expr *, 4> MutexUses;

  static bool isCVWait(const CXXMemberCallExpr *CE) {
    const CXXMethodDecl *MD = CE->getMethodDecl();
    return MD && isConditionVariable(MD->getParent()) && MD->getIdentifier() &&
           MD->getName().starts_with("wait");
  }
  static const CXXMemberCallExpr *asCVWait(const Stmt *St) {
    if (const auto *CS = dyn_cast_or_null<CompoundStmt>(St))
      St = CS->size() == 1 ? CS->body_front() : nullptr;
    const auto *E = dyn_cast_or_null<Expr>(St);
    const auto *CE =
        E ? dyn_cast<CXXMemberCallExpr>(E->IgnoreImplicit()) : nullptr;
    return CE && isCVWait(CE) ? CE : nullptr;
  }

public:
  MonitorAccessVisitor(Sema &S, bool Locked, const Stmt *Body = nullptr)
      : S(S), Locked(Locked) {
    // lock; then cv.wait(l, pred); or while (cond) cv.wait(l);
    const auto *CS = dyn_cast_or_null<CompoundStmt>(Body);
    if (!Locked || !CS || CS->body_empty())
      return;
    // Its result may be used too, as long as the wait still runs before
    // anything else: return cv.wait_for(...); bool b = cv.wait_for(...);
    // if (cv.wait_for(...)). A wait returns a bool or a cv_status, never a
    // borrow, and what follows the return or the if ends the prologue.
    for (const Stmt *St : llvm::drop_begin(CS->body())) {
      const auto *W = dyn_cast<WhileStmt>(St);
      const CXXMemberCallExpr *CE = asCVWait(W ? W->getBody() : St);
      bool Last = false;
      if (!CE) {
        if (const auto *R = dyn_cast<ReturnStmt>(St))
          CE = asCVWait(R->getRetValue());
        else if (const auto *If = dyn_cast<IfStmt>(St);
                 If && !If->getInit() && !If->getConditionVariable())
          CE = asCVWait(If->getCond());
        else if (const auto *DS = dyn_cast<DeclStmt>(St);
                 DS && DS->isSingleDecl())
          if (const auto *VD = dyn_cast<VarDecl>(DS->getSingleDecl());
              VD && VD->getInit() && !VD->getType()->isReferenceType())
            CE = asCVWait(VD->getInit());
        Last = !isa<DeclStmt>(St);
      }
      if (!CE)
        break;
      PrologueWaits.insert(CE);
      if (Last)
        break;
    }
  }
  bool TraverseAttributedStmt(AttributedStmt *AS) {
    for (const Attr *A : AS->getAttrs())
      if (isSuppressed(A))
        return true;
    return RecursiveASTVisitor::TraverseAttributedStmt(AS);
  }
  bool VisitCXXConstructExpr(CXXConstructExpr *CE) {
    StringRef L = stdRecordName(CE->getType());
    if (L == "scoped_lock" || L == "lock_guard" || L == "unique_lock")
      for (const Expr *A : CE->arguments())
        MutexUses.insert(A->IgnoreParenImpCasts());
    return true;
  }
  bool VisitMemberExpr(MemberExpr *E) {
    const auto *F = dyn_cast<FieldDecl>(E->getMemberDecl());
    // The mutex goes only to a lock and a wait: a helper given it could
    // unlock it, or wait on it, with borrows held.
    if (F && stdRecordName(F->getType()) == "mutex" &&
        isMonitorClass(dyn_cast<CXXRecordDecl>(F->getParent())) &&
        !MutexUses.contains(E))
      refuse(S, E->getMemberLoc(), Rule::UsingMonitorSMutexLock);
    if (F && isMonitorClass(dyn_cast<CXXRecordDecl>(F->getParent())) &&
        !isa<CXXThisExpr>(E->getBase()->IgnoreParenImpCasts()))
      refuse(S, E->getMemberLoc(), Rule::MonitorFieldOfOther,
             {nameOf(E->getMemberDecl())});
    return true;
  }
  bool VisitCXXMemberCallExpr(CXXMemberCallExpr *CE) {
    if (isCVWait(CE)) {
      if (!PrologueWaits.contains(CE))
        refuse(S, CE->getExprLoc(), Rule::WaitAfterMethodStart);
      for (const Expr *A : CE->arguments())
        MutexUses.insert(A->IgnoreParenImpCasts());
      // wait_until and wait_for take the time by reference and read it again
      // after each wakeup, while the monitor was unlocked and after the
      // predicate ran: either may have freed what *d_ or a field names.
      for (unsigned I = 1; I < CE->getNumArgs(); ++I) {
        const Expr *A = CE->getArg(I)->IgnoreParens();
        const auto *DRE = dyn_cast<DeclRefExpr>(A->IgnoreParenImpCasts());
        const auto *VD = DRE ? dyn_cast<VarDecl>(DRE->getDecl()) : nullptr;
        if (A->isPRValue() || isa<MaterializeTemporaryExpr>(A) ||
            (VD && VD->hasLocalStorage() && !VD->getType()->isReferenceType()))
          continue;
        refuse(S, A->getBeginLoc(), Rule::ConditionVariableWaitSTimeNot);
      }
    }
    const auto *MD = CE->getMethodDecl();
    const Expr *Obj = CE->getImplicitObjectArgument();
    if (Locked && MD && Obj && isMonitorClass(MD->getParent()) &&
        isa<CXXThisExpr>(Obj->IgnoreParenImpCasts()))
      refuse(S, CE->getExprLoc(), Rule::MonitorMethodCallingAnotherThis);
    return true;
  }
};
} // namespace

// Could the library call this swap with one object in two places? It swaps
// two objects of one type, through ADL swap(a, b) (ranges::swap, swap_ranges,
// optional::swap, ...) and iter_swap, and swap_ranges(r, r) passes each
// element as both. Our checker assumes a function's reference parameters do
// not overlap, which only holds for callers it checked. So a swap is refused
// when two of its places (the object, for a member, and each parameter)
// could name the same object. Two places are known apart only if both are
// non-const lvalue references (no temporary converted from the other) to
// unrelated, non-dependent types with no conversion operators: then the
// library's swap(x, x) cannot bind both. A place inside the other (h and
// h.log) can only come from a call we wrote, which the overlap check sees.
static bool swapPlacesMayAlias(ASTContext &Ctx, const FunctionDecl *FD) {
  SmallVector<QualType, 3> Places;
  bool Unknown = false;
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (MD && MD->isImplicitObjectMemberFunction())
    Places.push_back(Ctx.getCanonicalTagType(MD->getParent()));
  for (const ParmVarDecl *P : FD->parameters()) {
    QualType T = P->getType();
    if (!T->isLValueReferenceType() ||
        T->getPointeeType().isConstQualified())
      Unknown = true;
    Places.push_back(T.getNonReferenceType());
  }
  if (Places.size() < 2)
    return false;
  if (Unknown || FD->isVariadic() || FD->isTemplated())
    return true;
  auto Related = [](QualType A, QualType B) {
    if (A->isDependentType() || B->isDependentType())
      return true;
    A = A.getCanonicalType().getUnqualifiedType();
    B = B.getCanonicalType().getUnqualifiedType();
    if (A == B)
      return true;
    const auto *RA = A->getAsCXXRecordDecl(), *RB = B->getAsCXXRecordDecl();
    for (const CXXRecordDecl *R : {RA, RB})
      if (R && (!R->hasDefinition() ||
                !R->getVisibleConversionFunctions().empty()))
        return true;
    return RA && RB && RA->hasDefinition() && RB->hasDefinition() &&
           (RA->isDerivedFrom(RB) || RB->isDerivedFrom(RA));
  };
  for (unsigned I = 0; I < Places.size(); ++I)
    for (unsigned J = I + 1; J < Places.size(); ++J)
      if (Related(Places[I], Places[J]))
        return true;
  return false;
}

// A lock guard, or something holding one: std::lock_guard, unique_lock,
// scoped_lock, shared_lock, and the guards of safe::guarded and
// safe::synchronized.
static bool isLockType(QualType T, SendSeen &Seen) {
  T = T.getNonReferenceType().getCanonicalType();
  if (const auto *AT = dyn_cast<ConstantArrayType>(T.getTypePtr()))
    return isLockType(AT->getElementType(), Seen);
  const auto *RD = T->getAsCXXRecordDecl();
  if (!RD || !Seen.insert(T.getTypePtr()).second)
    return false;
  StringRef N = stdRecordName(RD);
  if (N == "lock_guard" || N == "unique_lock" || N == "scoped_lock" ||
      N == "shared_lock")
    return true;
  if (const auto *NS = dyn_cast<NamespaceDecl>(RD->getDeclContext());
      NS && NS->getIdentifier() && NS->getName() == "safe" &&
      NS->getParent()->isTranslationUnit() && RD->getIdentifier() &&
      (RD->getName() == "guard" || RD->getName() == "read_guard" ||
       RD->getName() == "write_guard"))
    return true;
  if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
    if (!allTypeArgs(CTSD->getTemplateArgs().asArray(),
                     [&](QualType A) { return !isLockType(A, Seen); }))
      return true;
  if (isInStd(RD) || !(RD = RD->getDefinition()))
    return false;
  for (const CXXBaseSpecifier &B : RD->bases())
    if (isLockType(B.getType(), Seen))
      return true;
  for (const FieldDecl *F : RD->fields())
    if (isLockType(F->getType(), Seen))
      return true;
  return false;
}

// A value a coroutine frame may hold while the task that owns it moves to
// another thread (Rust's Send for what a future holds): a const reference to
// a Sync object, a non-const one to a Send object, an owned Send value.
// Pointers are refused, function pointers aside.
static bool isFrameSend(QualType T) {
  T = T.getCanonicalType();
  llvm::SmallPtrSet<const void *, 8> Seen;
  if (T->isReferenceType()) {
    QualType P = T.getNonReferenceType();
    if (P->isFunctionType())
      return true;
    return P.isConstQualified() ? isSyncType(P, Seen)
                                : isSendType(P, Seen, /*UnderConst=*/false);
  }
  if (T->isFunctionPointerType())
    return true;
  // A library view is a reference to its elements, so it follows the same
  // rule: a read-only view needs elements several threads may read at once,
  // a writable one elements that may move between threads. Which object it
  // borrows, and for how long, is checked by the task's borrow of its
  // arguments; this only asks whether that use may happen on another thread.
  StringRef N = stdRecordName(T);
  if (N == "basic_string_view" || N == "span") {
    const auto *CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
        T->getAsCXXRecordDecl());
    if (!CTSD || CTSD->getTemplateArgs().size() == 0 ||
        CTSD->getTemplateArgs()[0].getKind() != TemplateArgument::Type)
      return false;
    QualType E = CTSD->getTemplateArgs()[0].getAsType().getCanonicalType();
    if (N == "basic_string_view")
      E.addConst();
    return E.isConstQualified() ? isSyncType(E, Seen)
                                : isSendType(E, Seen, /*UnderConst=*/false);
  }
  return isSendType(T.getUnqualifiedType(), Seen, /*UnderConst=*/false);
}

namespace {
// Safe C++: what a coroutine frame holds across co_await. The task that owns
// the frame may be resumed on another thread (by an executor, or a library
// awaitable completing there), so everything alive across a co_await must be
// Send: the variables in scope there, the parameters, *this, and the values
// of the enclosing full-expression evaluated before it (temporaries, an
// operand already computed, the object of a call whose argument awaits). A
// lock may not be held there: other code runs while the frame waits, and the
// unlock could happen on another thread. A task's parameters are checked even
// when its body never awaits: the frame holds them until it is started.
// Scopes, not liveness, decide what is alive: a variable whose last use is
// before the co_await still counts.
class AwaitFrameChecker {
public:
  AwaitFrameChecker(Sema &S, const FunctionDecl *Fn) : S(S), Fn(Fn) {}

  void run(const CoroutineBodyStmt *C) {
    bool Awaits = containsAwait(C->getBody());
    const CXXRecordDecl *RD = Fn->getReturnType()->getAsCXXRecordDecl();
    std::optional<SafeCXXThreadAttr::ThreadKind> K = libraryThreadKind(RD);
    bool SendResult =
        K == SafeCXXThreadAttr::Send || K == SafeCXXThreadAttr::Sync;
    if (!Awaits && !SendResult)
      return;
    const char *ParamFix =
        "a task may run on another thread; take it by value or by const "
        "reference to an object several threads may read at once";
    for (const ParmVarDecl *P : Fn->parameters())
      check(P, P->getLocation(), P->getType(),
            "a task parameter that is not safe to send to another thread",
            ParamFix);
    if (const auto *MD = dyn_cast<CXXMethodDecl>(Fn);
        MD && MD->isImplicitObjectMemberFunction() &&
        !MD->getParent()->isLambda())
      check(MD, MD->getLocation(),
            S.Context.getLValueReferenceType(
                MD->getFunctionObjectParameterType()),
            "a member task of a class that is not safe to share between "
            "threads",
            ParamFix);
    if (Awaits)
      walkStmt(C->getBody());
  }

private:
  Sema &S;
  const FunctionDecl *Fn;
  SmallVector<const VarDecl *, 16> Live;
  llvm::SmallPtrSet<const void *, 16> Reported;

  static bool containsAwait(const Stmt *St) {
    if (!St || isa<LambdaExpr>(St))
      return false;
    if (isa<CoawaitExpr>(St))
      return true;
    return llvm::any_of(St->children(),
                        [](const Stmt *C) { return containsAwait(C); });
  }

  void check(const void *Key, SourceLocation Loc, QualType T,
             const char *What, const char *Fix) {
    if (T.isNull() || T->isDependentType() || T->isVoidType() ||
        T->isPlaceholderType() || Reported.contains(Key))
      return;
    llvm::SmallPtrSet<const void *, 8> Seen;
    if (isLockType(T, Seen)) {
      Reported.insert(Key);
      ban(S, Rule::HeldAcrossAwait, Loc, "a lock held across co_await",
          "end the guard's scope before the co_await: other code runs while "
          "the frame waits, and it may resume on another thread");
    } else if (!isFrameSend(T)) {
      Reported.insert(Key);
      ban(S, Rule::HeldAcrossAwait, Loc, What, Fix);
    }
  }

  void checkAcross(const void *Key, SourceLocation Loc, QualType T) {
    check(Key, Loc, T,
          "a value that is not safe to send to another thread alive across "
          "co_await",
          "the frame may resume on another thread; end its scope before the "
          "co_await, or hold an owned value (a reference: const, to an "
          "object several threads may read at once)");
  }

  void walkStmt(const Stmt *St) {
    if (!St)
      return;
    if (const auto *E = dyn_cast<Expr>(St)) {
      if (containsAwait(E))
        visit(E);
      return;
    }
    if (const auto *DS = dyn_cast<DeclStmt>(St)) {
      for (const Decl *D : DS->decls())
        if (const auto *VD = dyn_cast<VarDecl>(D)) {
          walkStmt(VD->getInit());
          if (VD->hasLocalStorage())
            Live.push_back(VD);
        }
      return;
    }
    // co_return E is promise.return_value(E): only E is the program's.
    if (const auto *CR = dyn_cast<CoreturnStmt>(St)) {
      walkStmt(CR->getOperand());
      return;
    }
    // Every variable a statement declares (in a compound statement, a
    // condition, a for or range-for, a catch) ends with it.
    size_t N = Live.size();
    if (const auto *CS = dyn_cast<CXXCatchStmt>(St))
      if (const VarDecl *VD = CS->getExceptionDecl())
        Live.push_back(VD);
    for (const Stmt *C : St->children())
      walkStmt(C);
    Live.resize(N);
  }

  // Whether the expression contains a co_await; its other operands, whose
  // values may be held across it, are checked.
  bool visit(const Stmt *St) {
    if (!St || isa<LambdaExpr>(St))
      return false;
    if (const auto *A = dyn_cast<CoawaitExpr>(St)) {
      visit(A->getOperand());
      for (const VarDecl *VD : Live)
        checkAcross(VD, VD->getLocation(), VD->getType());
      // The awaited object stays in the frame until the co_await ends.
      if (const Expr *Op = A->getOperand()) {
        checkAcross(Op, Op->getBeginLoc(), Op->getType().getNonReferenceType());
        checkTemporaries(Op);
      }
      return true;
    }
    SmallVector<const Stmt *, 4> Kids;
    for (const Stmt *K : St->children())
      Kids.push_back(K);
    SmallVector<bool, 4> Has;
    bool Any = false;
    for (const Stmt *K : Kids) {
      Has.push_back(visit(K));
      Any |= Has.back();
    }
    if (Any)
      for (unsigned I = 0; I < Kids.size(); ++I)
        if (!Has[I])
          if (const auto *E = dyn_cast_or_null<Expr>(Kids[I]))
            held(E);
    return Any;
  }

  // The value of E, computed before a co_await in the same full-expression
  // and used after it.
  void held(const Expr *E) {
    checkTemporaries(E);
    E = E->IgnoreParens();
    if (isa<MaterializeTemporaryExpr>(E->IgnoreImpCasts()))
      return;
    // obj.f(co_await t): the object, not the bound member.
    if (const auto *ME = dyn_cast<MemberExpr>(E);
        ME && E->getType()->isSpecificPlaceholderType(BuiltinType::BoundMember))
      return held(ME->getBase());
    if (isa<CXXThisExpr>(E))
      return checkAcross(E, E->getBeginLoc(),
                         S.Context.getLValueReferenceType(
                             E->getType()->getPointeeType()));
    if (const auto *ICE = dyn_cast<ImplicitCastExpr>(E)) {
      if (ICE->getCastKind() == CK_FunctionToPointerDecay ||
          ICE->getCastKind() == CK_BuiltinFnToFnPtr)
        return;
      if (ICE->getCastKind() == CK_ArrayToPointerDecay &&
          isa<StringLiteral>(ICE->getSubExpr()->IgnoreParens()))
        return;
    }
    if (isa<OpaqueValueExpr>(E))
      return;
    QualType T = E->getType();
    if (E->isGLValue())
      T = S.Context.getLValueReferenceType(T);
    checkAcross(E, E->getBeginLoc(), T);
  }

  // A temporary lives to the end of its full-expression, past a co_await in
  // it.
  void checkTemporaries(const Stmt *St) {
    if (!St || isa<LambdaExpr>(St))
      return;
    if (const auto *M = dyn_cast<MaterializeTemporaryExpr>(St))
      checkAcross(M, M->getBeginLoc(), M->getType().getNonReferenceType());
    for (const Stmt *C : St->children())
      checkTemporaries(C);
  }
};
} // namespace

void clang::SafeCXXCheckFileScopeAsm(Sema &S, SourceLocation Loc) {
  if (!isTrusted(S, Loc))
    refuse(S, Loc, Rule::InlineAssembly,
           {"it is outside a function, where it can define or replace any "
            "function; if you have checked it yourself, write '__unsafe' "
            "before it"});
}

void clang::SafeCXXCheckFunction(Sema &S, const Decl *D,
                                 AnalysisDeclContext &AC) {
  // Its body is only asm, so nothing makes it return.
  if (D->hasAttr<NakedAttr>() && !isTrusted(S, D->getLocation()) &&
      !isSuppressed(D))
    refuse(S, D->getLocation(), Rule::InlineAssembly,
           {"a 'naked' function has no code to return to its caller"});
  // A method is refused with its class.
  if (const auto *FD = dyn_cast<FunctionDecl>(D);
      FD && !isa<CXXMethodDecl>(FD) && !FD->getDescribedFunctionTemplate())
    banPosingAsLibrary(S, FD);
  // The lock rules are body rules: an __unsafe body is not checked for them.
  if (!isTrusted(S, D->getLocation()) && !isSuppressed(D))
    if (const auto *FD = dyn_cast<FunctionDecl>(D); FD && FD->hasBody()) {
      const auto *MD = dyn_cast<CXXMethodDecl>(FD);
      // A method of an __unsafe class that opens with a lock on its own
      // mutex may wait right after it, as a monitor's method may.
      bool Locked = MD && MD->isInstance() && !isa<CXXConstructorDecl>(MD) &&
                    !isa<CXXDestructorDecl>(MD) &&
                    (isMonitorClass(MD->getParent()) ||
                     isTrustedClass(MD->getParent())) &&
                    locksFirst(MD);
      MonitorAccessVisitor(S, Locked, FD->getBody())
          .TraverseStmt(const_cast<Stmt *>(FD->getBody()));
      if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD))
        for (const CXXCtorInitializer *I : Ctor->inits())
          if (I->getInit())
            MonitorAccessVisitor(S, false)
                .TraverseStmt(const_cast<Expr *>(I->getInit()));
    }
  if (isTrusted(S, D->getLocation()))
    return;
  // __unsafe lifts the body's rules only: the signature is what callers are
  // checked against, so it is always checked.
  bool Unsafe = isSuppressed(D);
  if (const auto *FD = dyn_cast<FunctionDecl>(D);
      FD && isAllocationFunction(FD))
    refuse(S, FD->getLocation(), Rule::OperatorNewOperatorDeleteOurOwn);
  // What goes in or out of a monitor crosses threads: a copy constructor
  // taking const Monitor& would read another monitor's fields unlocked, and a
  // shared_ptr<int> handed in or out would be changed by two threads.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(D);
      MD && MD->isUserProvided() && isMonitorClass(MD->getParent())) {
    if (MD->isStatic())
      refuse(S, MD->getLocation(), Rule::MonitorStaticMethod, {nameOf(MD)});
    for (const ParmVarDecl *P : MD->parameters())
      if (!isSendType(P->getType().getUnqualifiedType()))
        refuse(S, P->getLocation(), Rule::MonitorParamSharedAcrossThreads,
               {nameOf(P), P->getType().getAsString(S.getPrintingPolicy())});
  }
  if (const auto *MD = dyn_cast<CXXMethodDecl>(D);
      MD && MD->isInstance() && MD->isUserProvided() &&
      !isa<CXXConstructorDecl>(MD) && !isa<CXXDestructorDecl>(MD) &&
      isMonitorClass(MD->getParent())) {
    QualType R = MD->getReturnType();
    if (!R->isVoidType() && !isSendType(R.getUnqualifiedType()))
      refuse(S, MD->getLocation(), Rule::MonitorMethodReturnsBorrowSharedObject);
    // A method that names no field (it only calls methods, which lock
    // themselves, or computes from its parameters) needs no lock. Whether the
    // body locks is the body's business, which __unsafe vouches for.
    if (!Unsafe && !locksFirst(MD) && namesOwnField(MD))
      refuse(S, MD->getLocation(), Rule::MonitorMethodDoesNotLockFirst);
  }
  if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
    checkLifetimeBoundSignature(S, FD);
    // The caller destroys a by-value parameter after the callee's locals and
    // on exits the callee does not see (a throw included), so the drop check
    // cannot order it against what it borrows.
    for (const ParmVarDecl *P : FD->parameters())
      if (!P->getType()->isReferenceType() &&
          holdsDestructingTrusted(P->getType()))
        refuse(S, P->getLocation(), Rule::UnsafeParamByValue, {nameOf(P)});
    // The library assigns, swaps and compares an object with itself
    // (swap_ranges of a range with itself): code it calls that way cannot
    // assume two parameters are different objects.
    // An '__unsafe' one in a [[gsl::Owner]] or '__unsafe' class is the class's
    // own storage code; its author answers for self-assignment, as for the
    // rest of it.
    if (const auto *MD = dyn_cast<CXXMethodDecl>(FD);
        MD && MD->isUserProvided() &&
        !((lifetimes::isSafeCXXOwnerClass(MD->getParent()) ||
           isTrustedClass(MD->getParent())) &&
          isSuppressed(MD)) &&
        (MD->isCopyAssignmentOperator() || MD->isMoveAssignmentOperator() ||
         (MD->getOverloadedOperator() == OO_Equal &&
          (MD->isTemplated() || MD->getPrimaryTemplate()))))
      refuse(S, FD->getLocation(), Rule::HandWrittenAssignment,
             {FD->getQualifiedNameAsString()});
    // A destructor that throws leaves containers holding a destroyed element
    // (libc++'s deque counts it as live), and every scope exit becomes an
    // exception edge.
    if (const auto *DD = dyn_cast<CXXDestructorDecl>(FD))
      if (const auto *Proto = DD->getType()->getAs<FunctionProtoType>();
          Proto && Proto->getExceptionSpecType() == EST_NoexceptFalse)
        refuse(S, FD->getLocation(), Rule::ThrowingDestructor,
               {nameOf(DD->getParent())});
    if (FD->getIdentifier() &&
        ((FD->getName() == "swap" && swapPlacesMayAlias(S.Context, FD)) ||
         FD->getName() == "iter_swap" || FD->getName() == "iter_move"))
      refuse(S, FD->getLocation(), Rule::SwapIterSwapIterMoveOurOwn);
    switch (FD->getOverloadedOperator()) {
    case OO_EqualEqual:
    case OO_ExclaimEqual:
    case OO_Less:
    case OO_Greater:
    case OO_LessEqual:
    case OO_GreaterEqual:
    case OO_Spaceship:
      if (llvm::any_of(FD->parameters(), isWritableRefParam) ||
          (isa<CXXMethodDecl>(FD) && cast<CXXMethodDecl>(FD)->isInstance() &&
           !cast<CXXMethodDecl>(FD)->isConst()))
        refuse(S, FD->getLocation(), Rule::ComparisonOperatorCanWrite);
      break;
    default:
      break;
    }
    if (isGrowingIterator(
            stdRecordName(FD->getReturnType().getNonReferenceType())))
      refuse(S, FD->getLocation(), Rule::ReturningStdBackInserterStdInserterStream);
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
        Ctor && lifetimes::isSafeCXXViewClass(Ctor->getParent()))
      checkViewFieldsDistinct(S, Ctor);
  }
  if (const auto *FD = dyn_cast<FunctionDecl>(D); FD && Unsafe) {
    QualType R = FD->getReturnType();
    // An assignment operator is taken to return *this.
    bool Names = getImplicitObjectLifetimeBound(FD) ||
                 lifetimes::isNormalAssignmentOperator(FD) ||
                 llvm::any_of(FD->parameters(), [](const ParmVarDecl *P) {
                   return P->hasAttr<LifetimeBoundAttr>();
                 });
    // An __unsafe class's members are called as unchecked calls: their
    // result borrows the object and every argument.
    // A function with no object and only scalar parameters can return only
    // what outlives every caller (a static, or new memory): nothing to name.
    // Only read-only results: a caller holding a borrow of a mutable static
    // could change it through a second call.
    QualType Pointee = R->isReferenceType() || R->isPointerType()
                           ? R->getPointeeType()
                           : QualType();
    bool NothingToName =
        !Pointee.isNull() && Pointee.isConstQualified() &&
        (!isa<CXXMethodDecl>(FD) || cast<CXXMethodDecl>(FD)->isStatic()) &&
        llvm::all_of(FD->parameters(), [](const ParmVarDecl *P) {
          return P->getType()->isScalarType() &&
                 !P->getType()->isPointerType() &&
                 !P->getType()->isMemberPointerType();
        });
    if ((R->isReferenceType() || R->isPointerType() ||
         lifetimes::isPointerLikeType(R)) &&
        !Names && !NothingToName && !lifetimes::getSafeCXXTrustedClassOf(FD))
      refuse(S, FD->getLocation(), Rule::UnsafeFunctionReturnsBorrow,
             {nameOf(FD)});
    if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(FD);
        Ctor && lifetimes::isSafeCXXViewClass(Ctor->getParent()))
      refuse(S, FD->getLocation(), Rule::UnsafeViewClassConstructor,
             {nameOf(Ctor->getParent())});
  }
  if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
    if (FD->isVariadic())
      refuse(S, FD->getLocation(), Rule::CVariadicFunction);
    // The body of a defaulted or deleted function is compiler-generated.
    if (FD->isDefaulted())
      return;
    // A constructor's or destructor's handler runs after the members are
    // destroyed.
    if (isa<CXXConstructorDecl, CXXDestructorDecl>(FD) &&
        isa_and_nonnull<CXXTryStmt>(FD->getBody()))
      refuse(S, FD->getLocation(), Rule::FunctionTryBlockConstructorDestructor);
    if (isa<CXXConversionDecl>(FD) && containsBorrow(FD->getReturnType()))
      refuse(S, FD->getLocation(), Rule::ConversionOperatorReferencePointerView);
    // A target of [[clang::lifetime_capture_by]] is Rust's `'s: 'out`: the
    // body may store into it only borrows of the parameters that name it
    // (the lifetime checker holds it to that), and callers take it to
    // borrow those arguments.
    for (const ParmVarDecl *P : FD->parameters())
      if (isMutableBorrowRef(P->getType()) &&
          !isUnchangedForwardingRef(S, FD, P) &&
          !lifetimes::isSafeCXXOutParam(FD, P))
        refuse(S, P->getLocation(), Rule::ParamRepointsCallerView,
               {P->getName().empty()
                    ? "#" + std::to_string(P->getFunctionScopeIndex() + 1)
                    : nameOf(P)});
    // Capturing into a copy the caller never sees says nothing.
    for (const ParmVarDecl *P : FD->parameters())
      if (lifetimes::isCaptureByTarget(FD, P)) {
        QualType PT = P->getType();
        if (!PT->isReferenceType() && !PT->isPointerType() &&
            !lifetimes::isPointerLikeType(PT))
          refuse(S, P->getLocation(), Rule::ClangLifetimeCaptureTargetParameterTaken);
      }
    for (const ParmVarDecl *P : FD->parameters()) {
      QualType PT = P->getType(), PObj = PT.getNonReferenceType();
      // A lambda or std::function parameter is held to the capture rules.
      const auto *PRD = PObj->getAsCXXRecordDecl();
      bool Callable = (PRD && PRD->isLambda()) ||
                      stdRecordName(PObj) == "function" ||
                      stdRecordName(PObj) == "move_only_function";
      if (!Callable && ((containsBorrow(PT) && !isTrackedBorrow(PT)) ||
                        (PT->isReferenceType() && containsBorrow(PObj) &&
                         !isTrackedBorrow(PObj))))
        refuse(S, P->getLocation(), Rule::ParameterWhoseTypeHoldsBorrowInside,
               {PT.getNonReferenceType().getUnqualifiedType().getAsString(
                   S.getPrintingPolicy())});
    }
    if (isMutableBorrowRef(FD->getReturnType()))
      refuse(S, FD->getLocation(), Rule::ReturningNonConstReferenceReferencePointer);
    for (const ParmVarDecl *P : FD->parameters())
      if (P->hasDefaultArg() && !P->hasUnparsedDefaultArg() &&
          !P->hasUninstantiatedDefaultArg() && containsBorrow(P->getType()) &&
          makesTemporary(P->getDefaultArg()))
        refuse(S, P->getLocation(), Rule::DefaultArgumentMakesTemporaryForBorrow);
    for (const ParmVarDecl *P : FD->parameters())
      if (DisallowedStd Bad = disallowedStdType(P->getType()))
        banStdType(S, P->getLocation(), Bad);
    if (DisallowedStd Bad = disallowedStdType(FD->getReturnType()))
      banStdType(S, FD->getLocation(), Bad);
    QualType R = FD->getReturnType();
    if (containsBorrow(R) && !isTrackedBorrow(R))
      refuse(S, FD->getLocation(), Rule::ReturningClassHoldsReferencePointerView);
  }
  // A delegating constructor's contract would have to be checked against
  // the target's; it is simpler to set the fields directly.
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(D);
      Ctor && Ctor->isDelegatingConstructor() &&
      lifetimes::getLifetimeParams(Ctor->getParent()))
    ban(S, Rule::LifetimeFieldUnbound, Ctor->getLocation(),
        "a delegating constructor in a class with lifetime parameters",
        "set the fields in its own initializer list, so its "
        "[[clang::lifetimes]] contract is checked against them");
  // A std::pmr field not marked [[clang::lifetime]] is on the default
  // resource: whatever builds it must be (isPmrDefaultExpr).
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(D))
    for (const CXXCtorInitializer *I : Ctor->inits())
      if (I->isWritten() && lifetimes::isSafeCXXPmrDefaultField(I->getMember()) &&
          !isPmrDefaultExpr(I->getInit()))
        refuse(S, I->getInit()->getBeginLoc(), Rule::PmrFieldNotDefault);
  // Every scalar field is set by every constructor (a default member
  // initializer, or a member initializer): a heap object is not zeroed.
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(D);
      Ctor && Ctor->isUserProvided() && !Ctor->isDelegatingConstructor()) {
    llvm::SmallPtrSet<const FieldDecl *, 8> Set;
    for (const CXXCtorInitializer *I : Ctor->inits())
      if (I->isWritten() && I->getMember())
        Set.insert(I->getMember());
    for (const FieldDecl *F : Ctor->getParent()->fields())
      if (F->getType()->isScalarType() && !F->hasInClassInitializer() &&
          !Set.contains(F) && !isRawTrustedField(F))
        ban(S, Rule::FieldWithoutDefault, Ctor->getLocation(),
            ("a constructor that leaves '" + F->getName().str() + "' unset")
                .c_str(),
            "give the field a default (int n = 0;) or set it in the "
            "constructor's initializer list");
  }
  if (Unsafe)
    return;
  // Anyone can write an explicit specialization of a member; it is not the
  // class's own code, but it would reach the fields that code keeps right.
  if (const auto *MD = dyn_cast<CXXMethodDecl>(D);
      MD && lifetimes::isSafeCXXOwnerClass(MD->getParent()) &&
      MD->getTemplateSpecializationKind() == TSK_ExplicitSpecialization)
    refuse(S, MD->getLocation(), Rule::OwnerMemberExplicitSpecialization,
           {nameOf(MD), nameOf(MD->getParent())});
  BanVisitor V(S);
  V.Fn = dyn_cast<FunctionDecl>(D);
  V.TraverseStmt(const_cast<Stmt *>(D->getBody()));
  if (const auto *C = dyn_cast_or_null<CoroutineBodyStmt>(D->getBody()))
    if (const auto *FD = dyn_cast<FunctionDecl>(D))
      AwaitFrameChecker(S, FD).run(C);
  if (const auto *Ctor = dyn_cast<CXXConstructorDecl>(D))
    for (const CXXCtorInitializer *I : Ctor->inits())
      if (I->isWritten()) {
        if (const FieldDecl *F = I->getMember(); F && isOwnerStorageField(F))
          refuse(S, I->getSourceLocation(), Rule::OwnerRawStorageInCheckedCode,
                 {nameOf(F)});
        if (const FieldDecl *F = I->getMember(); F && isRawTrustedField(F))
          refuse(S, I->getSourceLocation(),
                 Rule::UnsafeClassRawFieldInCheckedMember, {nameOf(F)});
        V.TraverseStmt(I->getInit());
        checkInitUsesOnlyBuiltMembers(S, I->getMember(), I->getInit());
        // A view class's initializers (base and delegating ones too) may not
        // make a temporary: the view would borrow it past the constructor.
        if (lifetimes::isSafeCXXViewClass(Ctor->getParent()) &&
            makesTemporary(I->getInit()))
          refuse(S, I->getSourceLocation(), Rule::ViewClassInitializerMakesTemporary);
      }
  SafeCXXCheckUseAfterMove(S, AC);
  NullChecker(S, AC).run();
  SmartMemberChecker(S, AC).run();
}

// The default or inherited constructor the compiler writes: each non-null
// smart pointer member must come out of its default member initializer
// non-null. Checked where the constructor is first used.
void clang::SafeCXXCheckImplicitCtor(Sema &S, const CXXConstructorDecl *Ctor,
                                     SourceLocation UseLoc) {
  const CXXRecordDecl *RD = Ctor->getParent();
  if (isTrusted(S, RD->getLocation()) || Ctor->isCopyOrMoveConstructor())
    return;
  for (const CXXCtorInitializer *I : Ctor->inits()) {
    const FieldDecl *F = I->getMember();
    if (!isNonnullField(F) || !I->getInit() ||
        isNonnullSmartValue(I->getInit(),
                            [](const Expr *) { return std::optional<bool>(); }))
      continue;
    std::string Name = F->getName().str();
    ban(S, Rule::MayBeNull, isTrusted(S, UseLoc) ? F->getLocation() : UseLoc,
        ("the constructor the compiler writes for '" + RD->getName() +
         "', which leaves non-null member '" + Name + "' empty")
            .str(),
        "give '" + Name +
            "' a default member initializer (= " + smartMaker(F->getType()) +
            "<...>(...)), write a constructor that sets it, or " +
            declareNullable(F));
  }
}

void clang::SafeCXXCheckFieldInit(Sema &S, const FieldDecl *Field,
                                  const Expr *Init) {
  if (isTrusted(S, Init->getBeginLoc()))
    return;
  if (isSuppressed(Field))
    return;
  BanVisitor V(S);
  V.FieldInitOf = dyn_cast<CXXRecordDecl>(Field->getParent());
  V.TraverseStmt(const_cast<Expr *>(Init));
  checkInitUsesOnlyBuiltMembers(S, Field, Init);
}

// A default argument runs in the caller, at every call that leaves it out, and
// calls do not look inside it, so it gets every ban a function body gets. It
// is checked once: where it is written, or for a template, each time it is
// instantiated (a dependent one cannot be checked before). It is checked
// even on an '__unsafe' function: it is part of the signature, and runs in
// the caller's code. Fn stays null, so member-only allowances do not apply.
void clang::SafeCXXCheckDefaultArg(Sema &S, const Expr *Arg) {
  if (!Arg || Arg->isInstantiationDependent() ||
      isTrusted(S, Arg->getBeginLoc()))
    return;
  BanVisitor V(S);
  V.TraverseStmt(const_cast<Expr *>(Arg));
}

// A scalar, an array of scalars, or a std::array of them: left as garbage by
// default-initialization.
static bool isIndeterminateByDefault(QualType T) {
  T = T.getCanonicalType();
  // A reference field must be bound by every constructor, so it is never
  // garbage; stdRecordName would also look through it to the array.
  if (T->isReferenceType())
    return false;
  if (const auto *AT = dyn_cast<ArrayType>(T.getTypePtr()))
    return isIndeterminateByDefault(AT->getElementType());
  if (T->isScalarType())
    return true;
  if (stdRecordName(T) == "array")
    if (const auto *CTSD =
            dyn_cast<ClassTemplateSpecializationDecl>(T->getAsCXXRecordDecl()))
      return CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type &&
             isIndeterminateByDefault(CTSD->getTemplateArgs()[0].getAsType());
  return false;
}

void clang::SafeCXXCheckLibraryPose(Sema &S, const CXXRecordDecl *RD) {
  banPosingAsLibrary(S, RD);
}

void clang::SafeCXXCheckRecord(Sema &S, const CXXRecordDecl *RD) {
  if (!isTrusted(S, RD->getLocation())) {
    for (const CXXBaseSpecifier &B : RD->bases())
      if (isMonitorClass(B.getType()->getAsCXXRecordDecl()))
        refuse(S, B.getBeginLoc(), Rule::ClassDerivedMonitor);
    if (isMonitorClass(RD)) {
      unsigned Mutexes = 0;
      for (const FieldDecl *F : RD->fields()) {
        Mutexes += stdRecordName(F->getType()) == "mutex";
        if (F->getAccess() != AS_private)
          refuse(S, F->getLocation(), Rule::MonitorFieldNotPrivate,
                 {nameOf(F)});
      }
      if (Mutexes > 1)
        refuse(S, RD->getLocation(), Rule::MonitorMoreOneMutex);
      if (RD->getNumBases())
        refuse(S, RD->getLocation(), Rule::MonitorWithBase, {nameOf(RD)});
      if (RD->friend_begin() != RD->friend_end())
        refuse(S, RD->getLocation(), Rule::MonitorWithFriends, {nameOf(RD)});
      for (const Decl *M : RD->decls())
        if (const auto *Nested = dyn_cast<CXXRecordDecl>(M);
            Nested && !Nested->isImplicit())
          refuse(S, Nested->getLocation(), Rule::ClassNestedMonitor);
    }
  }
  // A class of our own standing in for char_traits or an allocator is
  // trusted by the library for lengths and memory.
  if (!isTrusted(S, RD->getLocation()))
    for (const CXXBaseSpecifier &B : RD->bases()) {
      StringRef N = stdRecordName(B.getType());
      if (N == "char_traits" || N == "allocator")
        refuse(S, B.getBeginLoc(), Rule::CharTraitsAllocatorOurOwn);
    }
  // A checked class derived from an __unsafe one would reach its fields.
  if (!isTrusted(S, RD->getLocation()) && !isTrustedClass(RD) &&
      !RD->isLambda() && !isSuppressed(RD))
    for (const CXXBaseSpecifier &B : RD->bases())
      if (isTrustedClass(B.getType()->getAsCXXRecordDecl()))
        refuse(S, B.getBeginLoc(), Rule::CheckedClassDerivesUnsafe,
               {nameOf(RD), B.getType().getAsString(S.getPrintingPolicy())});
  // __unsafe on a class lets it declare what a checked class may not (its
  // raw fields); its other fields are held to the usual rules.
  if (isTrustedClass(RD) && !isTrusted(S, RD->getLocation()) &&
      !RD->isImplicit()) {
    // Only __unsafe bases: a conversion to a checked base (an interface, a
    // std container) would drop what the object borrows, and a checked base's
    // public fields and members would reach state the class's __unsafe code
    // relies on. Dependent bases are checked when the template is
    // instantiated.
    for (const CXXBaseSpecifier &B : RD->bases())
      if (!isTrustedClass(B.getType()->getAsCXXRecordDecl())) {
        // A library base cannot be marked __unsafe, so that fix is offered
        // only for a base of our own.
        const CXXRecordDecl *BD = B.getType()->getAsCXXRecordDecl();
        bool Ours = BD && !isTrusted(S, BD->getLocation());
        refuse(S, B.getBeginLoc(), Rule::UnsafeClassCheckedBase,
               {nameOf(RD), B.getType().getAsString(S.getPrintingPolicy()),
                Ours ? "1" : ""});
      }
    // The compiler's copy or move of a raw pointer leaves two objects whose
    // destructors both free it. Requiring all four to be declared (written,
    // = default or = delete) makes the author decide each one. A template is
    // checked through its instantiations.
    const CXXDestructorDecl *Dtor = RD->getDestructor();
    if (Dtor && Dtor->isUserProvided() &&
        llvm::any_of(RD->fields(), [](const FieldDecl *F) {
          return F->getType()->isPointerType() &&
                 !F->getType()->isFunctionPointerType();
        })) {
      bool CopyCtor = false, MoveCtor = false, CopyAssign = false,
           MoveAssign = false;
      for (const Decl *D : RD->decls()) {
        const auto *M = dyn_cast<CXXMethodDecl>(D);
        if (const auto *FTD = dyn_cast<FunctionTemplateDecl>(D))
          M = dyn_cast<CXXMethodDecl>(FTD->getTemplatedDecl());
        if (!M || M->isImplicit())
          continue;
        if (const auto *C = dyn_cast<CXXConstructorDecl>(M)) {
          CopyCtor |= C->isCopyConstructor();
          MoveCtor |= C->isMoveConstructor();
        }
        CopyAssign |= M->isCopyAssignmentOperator();
        MoveAssign |= M->isMoveAssignmentOperator();
      }
      std::string Missing;
      for (auto [Has, Name] : {std::pair{CopyCtor, "copy constructor"},
                               std::pair{CopyAssign, "copy assignment"},
                               std::pair{MoveCtor, "move constructor"},
                               std::pair{MoveAssign, "move assignment"}})
        if (!Has)
          Missing += (Missing.empty() ? "" : ", ") + std::string(Name);
      if (!Missing.empty())
        refuse(S, RD->getLocation(), Rule::UnsafeClassCopiesPointer,
               {nameOf(RD), Missing});
    }
    for (const FieldDecl *F : RD->fields()) {
      if (isRawTrustedField(F))
        continue;
      QualType T = F->getType();
      if (isIndeterminateByDefault(T) && !F->hasInClassInitializer())
        refuse(S, F->getLocation(), Rule::FieldWithoutDefault,
               {nameOf(F), fieldWithDefault(S, F)});
      if (DisallowedStd Bad = disallowedStdType(T))
        banStdType(S, F->getLocation(), Bad);
    }
    return;
  }
  if (RD->isLambda() || RD->isImplicit() || isTrusted(S, RD->getLocation()) ||
      isSuppressed(RD))
    return;
  if (RD->isUnion()) {
    if (!isOwnerStorageUnion(RD))
      refuse(S, RD->getLocation(), Rule::Union);
    return;
  }
  // A view class is a plain bundle of borrows and scalars: no user code runs
  // on it unseen (a destructor, a copy, an assignment, a virtual override),
  // and no field hides a borrow or a plain value from the checker.
  if (lifetimes::isSafeCXXViewClass(RD)) {
    auto Plain = [&](SourceLocation Loc, StringRef What) {
      refuse(S, Loc, Rule::ViewClassMember, {What.str(), nameOf(RD)});
      noteInferredViewClass(S, RD);
    };
    if (const CXXDestructorDecl *D = RD->getDestructor();
        D && D->isUserProvided())
      Plain(D->getLocation(), "a destructor");
    for (const CXXConstructorDecl *C : RD->ctors())
      if (C->isCopyOrMoveConstructor() && C->isUserProvided())
        Plain(C->getLocation(), "a copy or move constructor");
    for (const CXXMethodDecl *M : RD->methods()) {
      // Any written operator=, even from a value that holds no borrow (an
      // appending output iterator's *it = c), so that v = x always rebinds.
      if (M->getOverloadedOperator() == OO_Equal && !M->isImplicit() &&
          !M->isDefaulted())
        Plain(M->getLocation(), "an assignment operator");
      if (M->isVirtual())
        Plain(M->getLocation(), "a virtual method");
    }
    if (RD->getNumBases() != 0)
      Plain(RD->getLocation(), "a base class");
    for (const FieldDecl *F : RD->fields()) {
      QualType T = F->getType();
      // A view class field joins its borrows into the outer view's one
      // borrow, as a string_view field does; one with lifetime parameters
      // keeps them apart, which a single borrow cannot say.
      const CXXRecordDecl *FR = T->getAsCXXRecordDecl();
      bool OK = T->isReferenceType() ||
                (T->isPointerType() && !T->isFunctionPointerType()) ||
                (lifetimes::isPointerLikeType(T) &&
                 (!lifetimes::isSafeCXXViewClass(FR) ||
                  !lifetimes::getLifetimeParams(FR))) ||
                T->isScalarType();
      // A span or iterator over views borrows twice (the storage and what the
      // elements borrow); a view class field carries one borrow only.
      if (OK && !lifetimes::getSafeCXXViewSource(T).isNull())
        Plain(F->getLocation(),
              "a span or iterator over views as a field");
      else if (!OK && T->isArrayType())
        Plain(F->getLocation(), "an array field");
      else if (!OK)
        Plain(F->getLocation(), "a field of class type");
    }
  }
  // A view class's bases are view classes or empty: a base with fields could
  // own what the view's borrows point into.
  if (lifetimes::isSafeCXXViewClass(RD))
    for (const CXXBaseSpecifier &B : RD->bases())
      if (const auto *BR = B.getType()->getAsCXXRecordDecl();
          BR && !lifetimes::isSafeCXXViewClass(BR) && !BR->isEmpty()) {
        refuse(S, B.getBeginLoc(), Rule::ViewClassBaseNotView);
        noteInferredViewClass(S, RD);
      }
  // A base is held to the library list as a field is: a class deriving from
  // std::pmr::memory_resource would be a resource whose do_allocate the
  // checker never sees.
  for (const CXXBaseSpecifier &B : RD->bases())
    if (DisallowedStd Bad = disallowedStdType(B.getType()))
      banStdType(S, B.getBeginLoc(), Bad);
  // A resource of one's own would be one whose do_allocate the checker
  // never sees; the library's arenas are used as they are.
  for (const CXXBaseSpecifier &B : RD->bases())
    if (StringRef BN = stdRecordName(B.getType());
        BN == "memory_resource" || isPmrArenaName(BN))
      ban(S, Rule::PmrResourceNotDefault, B.getBeginLoc(), ("std::" + BN).str(),
          "a class may not derive from a std::pmr memory resource; use "
          "std::pmr::monotonic_buffer_resource or a pool resource as it is");
  for (const FieldDecl *F : RD->fields()) {
    QualType T = F->getType();
    if (hasAliasUnsafeCallableArg(T))
      refuse(S, F->getLocation(), Rule::WritableComparatorType,
             {nameOf(F)});
    // A heap object is not zeroed, and inherited, defaulted and out-of-line
    // constructors leave fields unset: every scalar field says its value.
    if (isIndeterminateByDefault(T) && !F->hasInClassInitializer())
      refuse(S, F->getLocation(), Rule::FieldWithoutDefault,
             {nameOf(F), fieldWithDefault(S, F)});
    if (F->isMutable())
      refuse(S, F->getLocation(), Rule::MutableField);
    if (lifetimes::isSafeCXXPmrDefaultField(F) && F->hasInClassInitializer() &&
        !isPmrDefaultExpr(F->getInClassInitializer()))
      refuse(S, F->getInClassInitializer()->getBeginLoc(),
             Rule::PmrFieldNotDefault);
    if (DisallowedStd Bad = disallowedStdType(T))
      banStdType(S, F->getLocation(), Bad);
    // A view class holds a view by value: a reference to a view can be a
    // reference to a temporary view.
    if (lifetimes::isSafeCXXViewClass(RD) && T->isReferenceType() &&
        containsBorrow(T.getNonReferenceType())) {
      refuse(S, F->getLocation(), Rule::ViewClassFieldRefersView);
      noteInferredViewClass(S, RD);
    }
    // A view class holds borrows and plain values: an owning field would be
    // something its own borrows could point into, which a copy breaks.
    if (lifetimes::isSafeCXXViewClass(RD) && !containsBorrow(T) &&
        T.isDestructedType()) {
      refuse(S, F->getLocation(), Rule::OwningFieldViewClass);
      noteInferredViewClass(S, RD);
    }
    // A class with lifetime parameters says which one each borrow is under.
    if (lifetimes::getLifetimeParams(RD) && containsBorrow(T) &&
        !F->hasAttr<LifetimeFieldAttr>())
      refuse(S, F->getLocation(), Rule::FieldHoldingReferencePointerViewIterator);
    llvm::SmallPtrSet<const CXXRecordDecl *, 8> Seen;
    if ((containsBorrow(T) || holdsLifetimeParamsClass(T, Seen)) &&
        !lifetimes::isSafeCXXViewClass(RD) && !isOwnerStorageField(F) &&
        !lifetimes::isSafeCXXPmrDefaultField(F))
      // A borrow stored in an object outlives anything the analysis can
      // follow. Owning types and indices can be stored.
      refuse(S, F->getLocation(), Rule::FieldBorrow,
             {nameOf(F), RD->isStruct() ? "struct" : "class", nameOf(RD),
              borrowAsReference(S, RD, F)});
  }
  // Brace initialization sets an aggregate's fields from outside the class.
  if (lifetimes::isSafeCXXOwnerClass(RD) && RD->hasDefinition() &&
      RD->isAggregate())
    refuse(S, RD->getLocation(), Rule::AggregateGslOwnerClass);
  // A copy or move the compiler writes copies the raw pointer, and both
  // objects then free it. One the class writes touches the storage, so it is
  // '__unsafe' and the class answers for it.
  if (!RD->isDependentContext() && hasRawPointerStorage(RD)) {
    S.ForceDeclarationOfImplicitMembers(const_cast<CXXRecordDecl *>(RD));
    // '= default', in the class or out of it, is the compiler's copy too.
    auto CompilerWritten = [](const CXXMethodDecl *MD) {
      return !MD->isDeleted() && (MD->isDefaulted() || !MD->isUserProvided());
    };
    bool Bad = llvm::any_of(RD->ctors(), [&](const CXXConstructorDecl *C) {
      return C->isCopyOrMoveConstructor() && CompilerWritten(C);
    });
    Bad |= llvm::any_of(RD->methods(), [&](const CXXMethodDecl *M) {
      return (M->isCopyAssignmentOperator() || M->isMoveAssignmentOperator()) &&
             CompilerWritten(M);
    });
    if (Bad)
      refuse(S, RD->getLocation(), Rule::GslOwnerClassOwnDestructorRaw);
  }
}

// Runs before the record check and before any member body is analyzed, so the
// class is checked and used exactly as if it were written with the mark. A
// template's pattern is marked when a field is a reference, so its
// specializations carry the mark as they would a written one; each
// specialization is also looked at on its own once its field types are known.
// A class with lifetime parameters tracks each borrow on its own and is left
// alone: a view class has a single borrow.
void clang::SafeCXXInferViewClass(Sema &S, CXXRecordDecl *RD) {
  if (RD->isUnion() || RD->isLambda() || RD->isImplicit() ||
      RD->hasAttr<OwnerAttr>() || RD->hasAttr<PointerAttr>() ||
      isTrusted(S, RD->getLocation()) || isSuppressed(RD) ||
      isTrustedClass(RD) || lifetimes::getLifetimeParams(RD) ||
      llvm::any_of(RD->fields(), [](const FieldDecl *F) {
        return F->hasAttr<LifetimeFieldAttr>();
      }))
    return;
  if (viewClassField(RD))
    RD->addAttr(PointerAttr::CreateImplicit(S.Context, nullptr));
}

void clang::SafeCXXCheckDefaulted(Sema &S, const FunctionDecl *FD,
                                  SourceLocation DefaultLoc) {
  const auto *MD = dyn_cast<CXXMethodDecl>(FD);
  if (!MD || isTrusted(S, DefaultLoc) || !hasRawPointerStorage(MD->getParent()))
    return;
  const auto *C = dyn_cast<CXXConstructorDecl>(MD);
  if ((C && C->isCopyOrMoveConstructor()) || MD->isCopyAssignmentOperator() ||
      MD->isMoveAssignmentOperator())
    refuse(S, DefaultLoc, Rule::GslOwnerClassOwnDestructorRaw);
}

void clang::SafeCXXCheckVar(Sema &S, const VarDecl *VD) {
  if (!VD->isLocalVarDeclOrParm())
    banPosingAsLibrary(S, VD);
  // A static member of an __unsafe class: only its __unsafe members name it
  // unless it is a plain constant (BanVisitor).
  if (VD->isStaticDataMember() &&
      isTrustedClass(dyn_cast<CXXRecordDecl>(VD->getDeclContext())))
    return;
  if (VD->hasGlobalStorage() && !isa<ParmVarDecl>(VD) &&
      !isTrusted(S, VD->getLocation()) && !isSuppressed(VD)) {
    // A static keeps what it borrowed on its first initialization.
    // An immutable one may hold borrows of other immutable statics; its
    // initializer is checked once clang knows whether it is constant
    // (SafeCXXCheckStaticTable). A declaration without one stays refused:
    // its definition may sit in a file Safe C++ never checks.
    bool MaybeTable = isImmutableStatic(VD, true) && VD->getInit();
    if (!MaybeTable && !VD->isConstexpr() && !isStringConstantVar(VD) &&
        containsBorrow(VD->getType()))
      refuse(S, VD->getLocation(), Rule::StaticGlobalHoldsReferencePointerView);
    // Statics are destroyed in an order nobody checks; user code run then
    // can read one that is already gone.
    if (!isPlainStaticType(VD->getType()))
      refuse(S, VD->getLocation(), Rule::StaticWithDestructor,
             {nameOf(VD)});
  }
  if (!VD->hasGlobalStorage() || VD->isConstexpr() ||
      VD->getType().isConstQualified() || isTrusted(S, VD->getLocation()) ||
      isSuppressed(VD) || isa<ParmVarDecl>(VD))
    return;
  // A thread_local number cannot race, and no borrow into it can dangle when
  // a hidden write changes it: a write replaces the value and frees nothing.
  // A thread_local container stays refused: a call the caller cannot see
  // (another function, or a recursive one) could grow it under a borrow.
  // An extern declaration stays refused: the definition, in a file Safe C++
  // never checks, may hand its address to another thread.
  QualType T = VD->getType();
  if (VD->getTLSKind() != VarDecl::TLS_None &&
      VD->isThisDeclarationADefinition() != VarDecl::DeclarationOnly &&
      !T.isVolatileQualified() &&
      (T->isArithmeticType() || T->isEnumeralType()))
    return;
  // A std::atomic of a number, bool or enum (or an atomic_flag) cannot race,
  // and nothing it holds can be freed: a store replaces the value, and its
  // destructor is trivial, so exit() on another thread destroys nothing in
  // use. A synchronized<T> stays refused: a call the caller cannot see could
  // lock it again while the caller holds its guard. Atomics of pointers stay
  // refused (they hold a borrow), as does an extern declaration.
  if (VD->isThisDeclarationADefinition() != VarDecl::DeclarationOnly &&
      !T.isVolatileQualified() && T->getAsCXXRecordDecl() &&
      isInStd(T->getAsCXXRecordDecl())) {
    StringRef N = stdRecordName(T.getCanonicalType());
    if (N == "atomic_flag")
      return;
    if (N == "atomic")
      if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(
              T->getAsCXXRecordDecl());
          CTSD && CTSD->getTemplateArgs().size() == 1 &&
          CTSD->getTemplateArgs()[0].getKind() == TemplateArgument::Type) {
        QualType A = CTSD->getTemplateArgs()[0].getAsType();
        if (A->isArithmeticType() || A->isEnumeralType())
          return;
      }
  }
  // Any function could modify it while a caller holds a borrow into it.
  refuse(S, VD->getLocation(), Rule::MutableGlobal, {nameOf(VD)});
}

bool clang::SafeCXXIsUnsafeFunction(const Decl *D) { return isSuppressed(D); }

// The library builds std::any and std::function from a deduced type in many
// places a call site never shows (vector::emplace_back, optional::emplace,
// pair's converting assignment, ...). Every such build instantiates one of
// their constructor, operator= or emplace templates, so check what each
// instantiation was given, however it was reached.
void clang::SafeCXXCheckStdLib(Sema &S) {
  // -fsafe-cxx predefines libc++'s hardening macros; libstdc++ and MSVC's STL
  // ignore them, so v[i] would compile with no bounds check. A std declared in
  // a system header means a standard library was included, and it must be
  // libc++. (The compiler declares std itself for operator new, and tests
  // write their own small std; neither is a standard library.)
  const SourceManager &SM = S.getSourceManager();
  Preprocessor &PP = S.getPreprocessor();
  // Another library's own version macro refuses the file even when it was
  // reached with -I (not a system header) or alongside a spoofed
  // _LIBCPP_VERSION; hadMacroDefinition also sees one #undef'd afterwards.
  for (const char *Foreign :
       {"__GLIBCXX__", "_GLIBCXX_RELEASE", "_MSVC_STL_VERSION", "_CPPLIB_VER"})
    if (const IdentifierInfo *II = PP.getIdentifierInfo(Foreign);
        II->hadMacroDefinition()) {
      SourceLocation Loc;
      if (const MacroDirective *MD = PP.getLocalMacroDirectiveHistory(II))
        Loc = MD->getLocation();
      refuse(S, Loc.isValid() ? Loc : SM.getLocForStartOfFile(SM.getMainFileID()),
             Rule::StandardLibraryLibc);
      return;
    }
  // libc++ defines _LIBCPP_VERSION in its own (system) headers. A definition
  // anywhere else (-D, the main file, a user header) is a claim to be libc++
  // that would let another library through, so it counts as not libc++.
  const IdentifierInfo *LibcxxII = PP.getIdentifierInfo("_LIBCPP_VERSION");
  for (const MacroDirective *MD = PP.getLocalMacroDirectiveHistory(LibcxxII);
       MD; MD = MD->getPrevious())
    if (isa<DefMacroDirective>(MD) && !SM.isInSystemHeader(MD->getLocation())) {
      refuse(S,
             MD->getLocation().isValid()
                 ? MD->getLocation()
                 : SM.getLocForStartOfFile(SM.getMainFileID()),
             Rule::StandardLibraryLibc);
      return;
    }
  NamespaceDecl *Std = S.getStdNamespace();
  if (!Std)
    return;
  if (PP.isMacroDefined("_LIBCPP_VERSION"))
    return;

  for (const NamespaceDecl *N : Std->redecls()) {
    if (N->isImplicit() || N->getLocation().isInvalid() ||
        !SM.isInSystemHeader(N->getLocation()))
      continue;

    // A named module does not export macros from its global module
    // fragment. Its producer checked these declarations with its own
    // preprocessor before emitting the BMI. SafeCXX is a NotCompatible
    // language option, so Clang rejects a BMI built without that check.
    // Never exempt a local declaration just because we also imported std.
    if (N->isFromASTFile() && N->getTopLevelOwningNamedModule())
      continue;

    refuse(S, N->getLocation(), Rule::StandardLibraryLibc);
    return;
  }
}

// -fsafe-cxx-check-effect-notes: names each standard library member this file
// calls by name that has no SafeCXXEffect or SafeCXXMember API note, and each
// std class it uses that has no SafeCXXOwns note and no borrow rule. Safe C++
// refuses such a member and takes such a class as holding a borrow, so a
// missing note refuses code rather than accepting it; the effects gate runs
// this over the Safe C++ programs and ports and fails on any name it prints.
void clang::SafeCXXCheckEffectNotes(Sema &S) {
  const SourceManager &SM = S.getSourceManager();
  unsigned MissingID = S.Diags.getCustomDiagID(
      DiagnosticsEngine::Remark, "no effect note for 'std::%0::%1'");
  unsigned NoOwnsID = S.Diags.getCustomDiagID(
      DiagnosticsEngine::Remark, "no owns note for 'std::%0'");
  unsigned DoneID = S.Diags.getCustomDiagID(
      DiagnosticsEngine::Remark,
      "checked the effect notes of %0 standard library members, %1 missing");
  struct V : RecursiveASTVisitor<V> {
    const SourceManager &SM;
    llvm::SetVector<const CXXMethodDecl *> Called;
    llvm::SetVector<const CXXRecordDecl *> Undecided;
    llvm::SmallPtrSet<const Type *, 32> SeenTypes;
    V(const SourceManager &SM) : SM(SM) {}
    // Every std class a borrow question can reach from this type: the type,
    // and the template arguments of a class noted as owning (they decide
    // whether it holds a borrow).
    void noteType(QualType T) {
      if (T.isNull() || T->isDependentType())
        return;
      T = T.getCanonicalType().getNonReferenceType();
      while (T->isPointerType() || T->isArrayType())
        T = T->isPointerType() ? T->getPointeeType().getCanonicalType()
                               : QualType(T->getArrayElementTypeNoTypeQual(), 0)
                                     .getCanonicalType();
      if (!SeenTypes.insert(T.getTypePtr()).second)
        return;
      const auto *RD = T->getAsCXXRecordDecl();
      if (lifetimes::getSafeCXXStdRecordName(RD).empty())
        return;
      if (!lifetimes::hasSafeCXXStdBorrowDecision(T)) {
        Undecided.insert(RD->getCanonicalDecl());
        return;
      }
      // A node handle is judged by its element types (containsSafeCXXBorrow),
      // not by the library node types it is made from.
      if (lifetimes::getSafeCXXOwnsNote(RD) != true ||
          RD->getName().contains("node_handle"))
        return;
      if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD))
        for (const TemplateArgument &A : CTSD->getTemplateArgs().asArray()) {
          if (A.getKind() == TemplateArgument::Type)
            noteType(A.getAsType());
          if (A.getKind() == TemplateArgument::Pack)
            for (const TemplateArgument &P : A.pack_elements())
              if (P.getKind() == TemplateArgument::Type)
                noteType(P.getAsType());
        }
    }
    bool VisitDeclaratorDecl(DeclaratorDecl *D) {
      noteType(D->getType());
      if (const auto *FD = dyn_cast<FunctionDecl>(D))
        noteType(FD->getReturnType());
      return true;
    }
    bool VisitExpr(Expr *E) {
      noteType(E->getType());
      return true;
    }
    bool shouldVisitTemplateInstantiations() const { return true; }
    bool shouldVisitImplicitCode() const { return true; }
    bool TraverseDecl(Decl *D) {
      // The library's own calls are its business: only what user code calls
      // is checked against the notes.
      if (D && !isa<TranslationUnitDecl>(D) &&
          SM.isInSystemHeader(D->getLocation()))
        return true;
      return RecursiveASTVisitor::TraverseDecl(D);
    }
    bool VisitCallExpr(CallExpr *CE) {
      const auto *MD = dyn_cast_or_null<CXXMethodDecl>(CE->getCalleeDecl());
      // API notes cannot name an implicit member or a special member; Safe
      // C++ rules on those without a note.
      // Every member called by name needs a note: Safe C++ refuses one with
      // none. API notes cannot name an operator or a special member; those
      // keep their own rules.
      if (MD && !MD->isImplicit() && MD->getIdentifier() &&
          !isa<CXXConstructorDecl, CXXDestructorDecl, CXXConversionDecl>(
              MD) &&
          lifetimes::isInStlNamespace(MD->getParent()))
        Called.insert(MD);
      return true;
    }
  } Visit(SM);
  Visit.TraverseDecl(S.Context.getTranslationUnitDecl());
  llvm::StringSet<> Seen;
  unsigned Missing = 0;
  for (const CXXMethodDecl *MD : Visit.Called) {
    if (MD->hasAttr<SafeCXXEffectAttr>() || MD->hasAttr<SafeCXXMemberAttr>())
      continue;
    std::string Name = MD->getDeclName().getAsString();
    if (!Seen.insert(MD->getParent()->getName().str() + "::" + Name).second)
      continue;
    ++Missing;
    S.Diag(MD->getLocation(), MissingID) << MD->getParent()->getName() << Name;
  }
  for (const CXXRecordDecl *RD : Visit.Undecided) {
    if (!Seen.insert(RD->getName().str()).second)
      continue;
    ++Missing;
    S.Diag(RD->getLocation(), NoOwnsID) << RD->getName();
  }
  S.Diag(SourceLocation(), DoneID) << Visit.Called.size() << Missing;
}

// Callers use whichever declaration they see, and the body is checked against
// its own, so every declaration of a function must state the same lifetime
// contract, and every declaration of a class the same lifetime parameters.
// Checked once the whole file is read: a narrower redeclaration after the
// definition misleads the callers after it.
void clang::SafeCXXCheckContractRedecls(Sema &S) {
  auto Names = [](auto Begin, auto End) {
    std::string Out;
    for (auto I = Begin; I != End; ++I)
      Out += (*I ? (*I)->getName() : StringRef("?")).str() + ",";
    return Out;
  };
  struct V : RecursiveASTVisitor<V> {
    Sema &S;
    decltype(Names) &N;
    V(Sema &S, decltype(Names) &N) : S(S), N(N) {}
    bool shouldVisitTemplateInstantiations() const { return false; }
    bool VisitFunctionDecl(FunctionDecl *FD) {
      if (!FD->isFirstDecl() || isTrusted(S, FD->getLocation()) ||
          std::next(FD->redecls_begin()) == FD->redecls_end())
        return true;
      // A declaration with none written inherits the earlier one's.
      std::optional<std::string> Seen;
      for (const FunctionDecl *R : FD->redecls()) {
        const auto *A = R->getAttr<LifetimeContractAttr>();
        std::string C = A ? N(A->bindings_begin(), A->bindings_end()) : "";
        if (Seen && *Seen != C) {
          refuse(S, R->getLocation(), Rule::DeclarationsDisagreeAboutClangLifetimes);
          return true;
        }
        Seen = C;
      }
      return true;
    }
    bool VisitCXXRecordDecl(CXXRecordDecl *RD) {
      if (!RD->isFirstDecl() || isTrusted(S, RD->getLocation()))
        return true;
      std::optional<std::string> Seen;
      for (const TagDecl *T : RD->redecls()) {
        const auto *A = T->getAttr<LifetimeParamsAttr>();
        std::string P = A ? N(A->params_begin(), A->params_end()) : "";
        if (Seen && *Seen != P) {
          refuse(S, T->getLocation(), Rule::DeclarationsClassDisagreeAboutClangLifetime);
          return true;
        }
        Seen = P;
      }
      return true;
    }
  } Vis(S, Names);
  Vis.TraverseDecl(S.getASTContext().getTranslationUnitDecl());
}

// The constructors and assignments of a holder like std::function that the
// program used, each with the callable type it was given. They are read from
// the library's instantiations, so a target that goes in through
// emplace_back, make_shared or an aggregate is seen as one passed directly.
static void checkConstCallTargets(Sema &S, const CXXRecordDecl *RD) {
  if (!RD)
    return;
  for (const Decl *D : RD->decls()) {
    const auto *FTD = dyn_cast<FunctionTemplateDecl>(D);
    if (!FTD)
      continue;
    const FunctionDecl *TD = FTD->getTemplatedDecl();
    if (!isa<CXXConstructorDecl>(TD) && TD->getOverloadedOperator() != OO_Equal)
      continue;
    for (const FunctionDecl *Spec : FTD->specializations()) {
      if (!Spec->isUsed())
        continue;
      const TemplateArgumentList *TA = Spec->getTemplateSpecializationArgs();
      if (!TA || !TA->size() || TA->get(0).getKind() != TemplateArgument::Type)
        continue;
      QualType T = TA->get(0).getAsType().getNonReferenceType();
      const auto *L = T->getAsCXXRecordDecl();
      // A lambda written in an __unsafe body is that body's business.
      if (L && L->isLambda() && isSuppressed(L) &&
          !isTrusted(S, Spec->getPointOfInstantiation()))
        continue;
      if (!canWriteThroughConstCall(T))
        continue;
      ban(S, Rule::MutableField, Spec->getPointOfInstantiation(),
          ("a std::" + RD->getName() +
           " target that can change its own state when called through const")
              .str(),
          "make the lambda non-mutable and capture by value or const "
          "reference, or pass the callable as a template parameter");
    }
  }
}

static void checkConstCallHolders(Sema &S, const NamespaceDecl *NS,
                                  llvm::SmallPtrSetImpl<const Decl *> &Seen) {
  if (!Seen.insert(NS).second)
    return;
  for (const Decl *D : NS->decls()) {
    if (const auto *Inner = dyn_cast<NamespaceDecl>(D)) {
      checkConstCallHolders(S, Inner, Seen);
      continue;
    }
    const auto *CTD = dyn_cast<ClassTemplateDecl>(D);
    // std::function's primary template is only declared; its
    // specializations come from a partial specialization. Visit each
    // template once, whichever declaration comes first.
    if (!CTD || !Seen.insert(CTD->getCanonicalDecl()).second)
      continue;
    for (const ClassTemplateSpecializationDecl *CS :
         CTD->getCanonicalDecl()->specializations())
      if (runsTargetThroughConst(CS))
        checkConstCallTargets(S, CS->getDefinition());
  }
}

void clang::SafeCXXCheckErasedStores(Sema &S) {
  NamespaceDecl *Std = S.getStdNamespace();
  if (!Std)
    return;
  auto CheckMembers = [&](const CXXRecordDecl *RD, StringRef Name) {
    for (const Decl *D : RD->decls()) {
      const auto *FTD = dyn_cast<FunctionTemplateDecl>(D);
      if (!FTD)
        continue;
      // Only what stores a value: other member templates (any's cast
      // helpers) are given reference types they do not keep.
      const FunctionDecl *TD = FTD->getTemplatedDecl();
      if (!isa<CXXConstructorDecl>(TD) &&
          TD->getOverloadedOperator() != OO_Equal &&
          !(TD->getIdentifier() &&
            (TD->getName() == "emplace" || TD->getName() == "reset")))
        continue;
      for (const FunctionDecl *Spec : FTD->specializations()) {
        // Overload resolution declares candidates it does not pick.
        if (!Spec->isUsed())
          continue;
        const TemplateArgumentList *TA = Spec->getTemplateSpecializationArgs();
        if (!TA || !TA->size())
          continue;
        // A shared_ptr keeps its deleter and allocator in the control block
        // and runs the deleter when the last owner lets go.
        bool Shared = Name == "shared_ptr";
        bool Bad = false;
        // A lambda written in an __unsafe body, stored right there: that
        // body is not checked. Stored anywhere else, the call's own check
        // in that checked body (checkErasedStore) or this one, at a point in
        // the library, still refuses it.
        bool InUserCode = !isTrusted(S, Spec->getPointOfInstantiation());
        allTypeArgs(Shared ? TA->asArray() : TA->asArray().take_front(), [&](QualType T) {
          T = T.getNonReferenceType();
          const auto *L = T->getAsCXXRecordDecl();
          if (InUserCode && L && L->isLambda() && isSuppressed(L))
            return true;
          Bad |= stdRecordName(T) != Name && !(Shared && T->isPointerType()) &&
                 containsBorrow(T);
          return true;
        });
        if (!Bad)
          continue;
        ban(S, Rule::BuildingLibraryClassMayKeepBorrow, Spec->getPointOfInstantiation(),
            Shared ? "a std::shared_ptr deleter or allocator that holds a "
                     "reference, view or iterator"
                   : ("a std::" + Name + " holding a reference, view, iterator "
                                         "or a lambda that borrows")
                         .str()
                         .c_str(),
            "it hides the borrow from the checker; capture or store by value");
      }
    }
  };
  // Every holder that runs its target from a const operator() (found by
  // that property, wherever the library declares it): what goes in must not
  // change itself when called through const.
  llvm::SmallPtrSet<const Decl *, 16> SeenDC;
  for (const NamespaceDecl *N : Std->redecls())
    checkConstCallHolders(S, N, SeenDC);
  for (StringRef Name : {"any", "function", "shared_ptr"}) {
    LookupResult R(S, &S.Context.Idents.get(Name), SourceLocation(),
                   Sema::LookupOrdinaryName);
    if (!S.LookupQualifiedName(R, Std))
      continue;
    for (NamedDecl *ND : R) {
      if (const auto *RD = dyn_cast<CXXRecordDecl>(ND); RD && RD->hasDefinition())
        CheckMembers(RD->getDefinition(), Name);
      if (const auto *CTD = dyn_cast<ClassTemplateDecl>(ND))
        for (const ClassTemplateSpecializationDecl *CS : CTD->specializations())
          if (CS->hasDefinition())
            CheckMembers(CS->getDefinition(), Name);
    }
  }
}

void clang::SafeCXXCheckStaticTable(Sema &S, const VarDecl *VD) {
  if (!VD->hasGlobalStorage() || isa<ParmVarDecl>(VD) || !VD->getInit() ||
      isTrusted(S, VD->getLocation()) || isSuppressed(VD))
    return;
  if (isStringConstantVar(VD) || !containsBorrow(VD->getType())) {
    // Any other namespace-scope or static member initializer gets the checks
    // a function body gets as well: without this walk, a kind the table
    // refuses was accepted there (a static local's is part of its function
    // body already).
    if (!VD->isLocalVarDecl()) {
      BanVisitor V(S);
      V.TraverseStmt(const_cast<Expr *>(VD->getInit()));
    }
    return;
  }
  // A mutable one is refused by SafeCXXCheckVar already.
  if (!VD->isConstexpr() && !isImmutableStatic(VD, true))
    return;
  // Constant evaluation rules out undefined behavior but not a view whose
  // length overruns what it points at (string_view("ab", 100)), so the
  // initializer gets the checks a function body gets (a static local's is
  // part of its function body already).
  BanVisitor V(S);
  V.StaticTableInit = true;
  if (!VD->isLocalVarDecl())
    V.TraverseStmt(const_cast<Expr *>(VD->getInit()));
  if (!isStaticConstTableVar(VD))
    refuse(S, VD->getLocation(), Rule::StaticHoldsPointerReferenceSomethingStatic);
}

void clang::SafeCXXCheckGlobalInit(Sema &S, const VarDecl *VD) {
  // A global built at run time can read another global before it is built
  // (or after it is destroyed), in an order nobody checks. Runs once clang has
  // decided whether the initializer is constant.
  if (!VD->hasGlobalStorage() || VD->isLocalVarDecl() || !VD->getInit() ||
      isa<ParmVarDecl>(VD) || VD->isConstexpr() ||
      VD->hasConstantInitialization() || isTrusted(S, VD->getLocation()) ||
      isSuppressed(VD) || VD->isTemplated())
    return;
  refuse(S, VD->getLocation(), Rule::GlobalBuiltAtRunTime);
}
