//===--- SemaSafeCXX.h - Safe C++ (-fsafe-cxx) checks -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Safe C++ rejects the C++ constructs that can break memory safety and the
// borrow errors the lifetime analysis finds. Bounds are checked at run time by
// hardened libc++ (set up by the driver).
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_SEMA_SEMASAFECXX_H
#define LLVM_CLANG_LIB_SEMA_SEMASAFECXX_H

#include "llvm/ADT/ArrayRef.h"
#include <string>

namespace clang {
class AnalysisDeclContext;
class CXXConstructorDecl;
class CXXRecordDecl;
class Decl;
class Expr;
class FieldDecl;
class FunctionDecl;
class Sema;
class SourceLocation;
class VarDecl;

/// A Safe C++ refusal rule: one error code each (SafeCXXErrors.def).
enum class SafeCXXRule : unsigned {
#define SCX(Num, Safety, Name, Error, Notes) Name,
#include "clang/Sema/SafeCXXErrors.def"
};
/// The safety rules those refusals enforce (SafetyRules.def).
enum class SafetyRule : unsigned {
#define SAFETY_RULE(Num, Name, Title, Text) Name = Num,
#include "clang/Sema/SafetyRules.def"
};
/// The rule's code, 'SCXnnnn'.
std::string safeCXXCode(SafeCXXRule R);
/// Refuses under rule R at Loc: its error, then one note per fix, each at its
/// entry in NoteLocs (the declaration to change) or at Loc. Args fill %0 to %9.
void SafeCXXRefuse(Sema &S, SourceLocation Loc, SafeCXXRule R,
                   llvm::ArrayRef<std::string> Args = {},
                   llvm::ArrayRef<SourceLocation> NoteLocs = {});

/// SCX0001's "make 'a' and 'b' const: <signature>" fix for Call, whose
/// arguments Overlapping overlap: returns the quoted parameter names and sets
/// Sig and DeclLoc (the declaration to change), or returns "" when the callee
/// writes through one of them or its body is not visible.
std::string SafeCXXConstParamsFix(Sema &S, const Expr *Call,
                                  llvm::ArrayRef<const Expr *> Overlapping,
                                  std::string &Sig, SourceLocation &DeclLoc);

/// A Safe C++ error. These leave the AST valid, so the analyses keep running
/// after one and the first build shows every error.
bool isSafeCXXDiag(unsigned DiagID);
/// A function marked __unsafe ([[clang::suppress("safe-cxx")]]): its body is
/// not checked; its callers are, against its signature.
bool SafeCXXIsUnsafeFunction(const Decl *D);
/// Makes every lifetime-safety finding a hard error.
void SafeCXXInitialize(Sema &S);
/// Checks every std::any and std::function the translation unit built.
void SafeCXXCheckErasedStores(Sema &S);
/// Safe C++'s bounds checks are libc++'s hardening: refuse a translation unit
/// that uses another standard library, where they would silently be absent.
void SafeCXXCheckStdLib(Sema &S);
void SafeCXXCheckContractRedecls(Sema &S);
/// -fsafe-cxx-check-effect-notes: every method of the standard classes the
/// translation unit instantiated must get the same answers from its API note
/// as from the tables the note replaces.
void SafeCXXCheckEffectNotes(Sema &S);
/// Bans and the use-after-move check for one function body.
/// Refuses an asm declaration outside a function in checked code.
void SafeCXXCheckFileScopeAsm(Sema &S, SourceLocation Loc);
void SafeCXXCheckFunction(Sema &S, const Decl *D, AnalysisDeclContext &AC);
void SafeCXXCheckUseAfterMove(Sema &S, AnalysisDeclContext &AC);
/// Unions, raw pointer, reference, view and mutable fields.
void SafeCXXCheckRecord(Sema &S, const CXXRecordDecl *RD);
/// A class of checked code declared where the checker takes it for the
/// library (std specializations, reserved-name namespaces); templates too.
void SafeCXXCheckLibraryPose(Sema &S, const CXXRecordDecl *RD);
/// A class of user code with a reference or view field is a view class: it
/// gets an implicit [[gsl::Pointer]] when its definition is complete.
void SafeCXXInferViewClass(Sema &S, CXXRecordDecl *RD);
// A copy or move defaulted outside its class, which the record check cannot
// see.
void SafeCXXCheckDefaulted(Sema &S, const FunctionDecl *FD,
                           SourceLocation DefaultLoc);
/// A default or inherited constructor the compiler wrote, at its first use:
/// its non-null smart pointer members must start non-null.
void SafeCXXCheckImplicitCtor(Sema &S, const CXXConstructorDecl *Ctor,
                              SourceLocation UseLoc);
/// A default member initializer, which runs in every constructor.
void SafeCXXCheckFieldInit(Sema &S, const FieldDecl *Field, const Expr *Init);
/// A default argument, which runs in every call that leaves it out.
void SafeCXXCheckDefaultArg(Sema &S, const Expr *Arg);
/// A global whose initializer is not constant (after clang has decided).
void SafeCXXCheckGlobalInit(Sema &S, const VarDecl *VD);
/// A static that holds borrows: each must be of an immutable static built at
/// compile time (after clang has decided whether the initializer is constant).
void SafeCXXCheckStaticTable(Sema &S, const VarDecl *VD);
/// Mutable globals and statics.
void SafeCXXCheckVar(Sema &S, const VarDecl *VD);
} // namespace clang

#endif
