//===--- SafeCRules.h - Safe C error codes --------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_SEMA_SAFECRULES_H
#define LLVM_CLANG_SEMA_SAFECRULES_H

#include "llvm/Support/FormatVariadic.h"
#include <string>

namespace clang {
class DiagnosticIDs;

/// What a Safe C error is about: one error code each (SafeCErrors.def).
enum class SafeCRule {
#define SC(Num, Safety, Name, Title) Name,
#include "clang/Sema/SafeCErrors.def"
};

/// The code as printed, such as "SC0001". Inline: ClangIR's code generation
/// uses it, and does not link Sema.
inline std::string safeCCode(SafeCRule R) {
  static constexpr unsigned Nums[] = {
#define SC(Num, Safety, Name, Title) Num,
#include "clang/Sema/SafeCErrors.def"
  };
  return llvm::formatv("SC{0,0+4}", Nums[unsigned(R)]).str();
}

/// The code of a Safe C error that is a warning, or an ordinary error, in other
/// modes; "" if it has none.
std::string safeCDiagCode(DiagnosticIDs &IDs, unsigned ID);
} // namespace clang

#endif
