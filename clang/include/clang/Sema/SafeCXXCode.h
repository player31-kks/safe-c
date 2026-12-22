//===--- SafeCXXCode.h - Safe C++ codes of shared errors --------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_SEMA_SAFECXXCODE_H
#define LLVM_CLANG_SEMA_SAFECXXCODE_H

#include <string>

namespace clang {
class DiagnosticIDs;

/// The code ('SCXnnnn') of a Safe C++ error that is a warning in other modes,
/// or "" if it has none.
std::string safeCXXDiagCode(DiagnosticIDs &IDs, unsigned ID);
} // namespace clang

#endif
