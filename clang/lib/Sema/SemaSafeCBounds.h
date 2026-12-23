//===--- SemaSafeCBounds.h - Safe C static bounds ---------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// In a function whose bounds are proven (safec::boundsProven), every check
// CodeGen would emit is a proof obligation. This analysis proves each one from
// the source or reports it; CodeGen emits no check for a proven one. Other
// functions keep their run-time checks and are not analyzed.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_SEMA_SEMASAFECBOUNDS_H
#define LLVM_CLANG_LIB_SEMA_SEMASAFECBOUNDS_H

#include <string>

namespace clang {
class AnalysisDeclContext;
class Decl;
class Expr;
class FunctionDecl;
class Sema;

/// Proves or reports every bounds obligation in one function body, and
/// records the verdicts in ASTContext::SafeCBoundsVerdicts.
void checkSafeCStaticBounds(Sema &S, const Decl *D, AnalysisDeclContext &AC);

/// D's body calls a function with a _Pre, which every caller proves, whether
/// or not its own bounds are proven.
bool safeCCallsPre(const Decl *D);

/// Whether the prover can read Cond, a _Pre written on FD: comparisons joined
/// by '&&' of sums and differences of integer parameters and constants.
/// Reports it if not. Key gets the condition in a canonical form.
bool checkSafeCPre(Sema &S, const FunctionDecl *FD, const Expr *Cond,
                   std::string &Key);

/// A redeclaration repeats the _Pre of the first declaration, or has none.
void checkSafeCPreRedecl(Sema &S, const FunctionDecl *FD);
} // namespace clang

#endif
