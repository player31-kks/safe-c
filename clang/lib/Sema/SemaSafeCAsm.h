//===--- SemaSafeCAsm.h - Inline assembly allowed in Safe C -----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_SEMA_SEMASAFECASM_H
#define LLVM_CLANG_LIB_SEMA_SEMASAFECASM_H

#include "clang/Basic/IdentifierTable.h"
#include "clang/Basic/LLVM.h"
#include "llvm/ADT/ArrayRef.h"
#include <string>

namespace clang {
class ASTContext;
class Expr;

struct SafeCAsm {
  unsigned NumOutputs, NumLabels;
  llvm::ArrayRef<IdentifierInfo *> Names;
  llvm::ArrayRef<Expr *> Constraints, Exprs, Clobbers;
  Expr *AsmString;
};

/// Why an asm statement with instructions is refused in Safe C, or "" if it
/// only computes an integer from its integer operands.
std::string whySafeCAsmRefused(const ASTContext &Ctx, const SafeCAsm &A);
} // namespace clang

#endif
