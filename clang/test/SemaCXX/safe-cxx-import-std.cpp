// A checked producer sees libc++'s version macro, its importers do not.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++23 -fsafe-cxx -Wno-reserved-module-identifier -isystem %t/sys -emit-module-interface %t/std.cppm -o %t/std.pcm
// RUN: %clang_cc1 -std=c++23 -fsafe-cxx -fmodule-file=std=%t/std.pcm -emit-module-interface %t/api.cppm -o %t/api.pcm
// RUN: %clang_cc1 -std=c++23 -fsafe-cxx -fprebuilt-module-path=%t -fsyntax-only %t/main.cpp
// RUN: not %clang_cc1 -std=c++23 -fsafe-cxx -fprebuilt-module-path=%t -fsyntax-only -DDANGLING %t/main.cpp 2>&1 | FileCheck %s --check-prefix=LIFETIME
// RUN: not %clang_cc1 -std=c++23 -fsafe-cxx -fprebuilt-module-path=%t -fsyntax-only -DOVERLAP %t/main.cpp 2>&1 | FileCheck %s --check-prefix=BORROW
// RUN: not %clang_cc1 -std=c++23 -fsafe-cxx -fprebuilt-module-path=%t -isystem %t/sys -fsyntax-only -DMIXED %t/main.cpp 2>&1 | FileCheck %s --check-prefix=LIB
// RUN: not %clang_cc1 -std=c++23 -fsafe-cxx -Wno-reserved-module-identifier -isystem %t/sys -DFOREIGN -emit-module-interface %t/std.cppm -o %t/foreign.pcm 2>&1 | FileCheck %s --check-prefix=LIB
// RUN: %clang_cc1 -std=c++23 -Wno-reserved-module-identifier -isystem %t/sys -emit-module-interface %t/std.cppm -o %t/plain.pcm
// RUN: not %clang_cc1 -std=c++23 -fsafe-cxx -fmodule-file=std=%t/plain.pcm -emit-module-interface %t/api.cppm -o %t/unchecked.pcm 2>&1 | FileCheck %s --check-prefix=CONFIG
// LIB: error: {{.*}}[SCX0195]
// BORROW: error: {{.*}}[SCX0001]
// LIFETIME: error: {{.*}}[SCX0215]
// CONFIG: configuration mismatch

//--- sys/lib.hpp
#ifndef FOREIGN
#define _LIBCPP_VERSION 240000
#endif
namespace std { inline constexpr int answer = 42; }

//--- sys/other.hpp
namespace std { struct foreign {}; }

//--- std.cppm
module;
#include <lib.hpp>
export module std;
export namespace std { using std::answer; }

//--- api.cppm
export module api;
import std;
#ifdef _LIBCPP_VERSION
#error named modules must not leak macros
#endif
static_assert(std::answer == 42);
export const int &view(const int &x [[clang::lifetimebound]]);
export void copy_to(int &dst, const int &src);

//--- main.cpp
import std;
import api;
#ifdef MIXED
#include <other.hpp>
#endif
int test() {
  int a = std::answer, b = 0;
#ifdef DANGLING
  const int &r = view(42);
  return r;
#elif defined(OVERLAP)
  copy_to(a, a);
#else
  copy_to(b, a);
#endif
  return b;
}
